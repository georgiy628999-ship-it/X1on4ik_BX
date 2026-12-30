#include <jni.h>
#include <android/log.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <fcntl.h>
#include <cmath>
#include <string>
#include <vector>
#include <signal.h>
#include <sys/wait.h>

#define LOG_TAG "X1on4ik"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

// ---- RVAs (из ext_game.h, версия 1.2.0) ----
static const uintptr_t RVA_YJF_TYPEINFO  = 0xD048D30;
static const uintptr_t RVA_CAM_TYPEINFO  = 0xD0310F8;
static const uintptr_t RVA_STEAM_TYPEINFO= 0xD03C980;
static const uintptr_t OFF_CAM_VIEW      = 0x70;
static const uintptr_t OFF_CAM_PROJ      = 0xB0;
static const uintptr_t OFF_STEAM_CAM     = 0x108;

static int g_pid = -1;
static uintptr_t g_unity = 0;
static volatile bool g_running = false;

static int g_r_fd_in = -1, g_r_fd_out = -1;
static pid_t g_r_pid = -1;

static bool reader_start(const char* reader_path, int pid) {
    int in_pipe[2], out_pipe[2];
    if (pipe(in_pipe) || pipe(out_pipe)) return false;
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "%s %d", reader_path, pid);
    pid_t p = fork();
    if (p == 0) {
        dup2(in_pipe[0], STDIN_FILENO);
        dup2(out_pipe[1], STDOUT_FILENO);
        close(in_pipe[0]); close(in_pipe[1]);
        close(out_pipe[0]); close(out_pipe[1]);
        execl("/system/bin/su", "su", "-c", cmd, nullptr);
        _exit(127);
    }
    close(in_pipe[0]); close(out_pipe[1]);
    g_r_fd_in = in_pipe[1];
    g_r_fd_out = out_pipe[0];
    g_r_pid = p;
    return true;
}

static bool reader_read(uintptr_t addr, void* dst, size_t len) {
    if (g_r_fd_in < 0 || len == 0) return false;
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "R %llx %zu\n", (unsigned long long)addr, len);
    if (write(g_r_fd_in, cmd, strlen(cmd)) <= 0) return false;
    char hdr[64]; size_t got = 0;
    while (got < sizeof(hdr) - 1) {
        ssize_t n = read(g_r_fd_out, hdr + got, 1);
        if (n <= 0) return false;
        got++;
        if (hdr[got - 1] == '\n') break;
    }
    hdr[got] = 0;
    if (strncmp(hdr, "OK", 2) != 0) return false;
    size_t nbytes = 0;
    sscanf(hdr + 3, "%zu", &nbytes);
    if (nbytes < len) len = nbytes;
    size_t total = 0;
    while (total < len) {
        ssize_t n = read(g_r_fd_out, (char*)dst + total, len - total);
        if (n <= 0) return false;
        total += n;
    }
    return true;
}

template <typename T>
static bool rd(uintptr_t addr, T& out) { return reader_read(addr, &out, sizeof(T)); }

// ---- базовые вещи ----
static int find_pid(const char* pkg) {
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "pidof %s", pkg);
    FILE* f = popen(cmd, "r");
    if (!f) return -1;
    int pid = -1;
    if (fscanf(f, "%d", &pid) != 1) pid = -1;
    pclose(f);
    return pid;
}

static uintptr_t find_base(int pid, const char* module) {
    char path[64];
    snprintf(path, sizeof(path), "/proc/%d/maps", pid);
    FILE* f = fopen(path, "r");
    if (!f) return 0;
    char line[512]; uintptr_t base = 0;
    while (fgets(line, sizeof(line), f)) {
        if (strstr(line, module)) { base = strtoull(line, nullptr, 16); break; }
    }
    fclose(f);
    return base;
}

// сканирование памяти на указатели == val (упрощённое, через чтение большими блоками)
static std::vector<uintptr_t> scan_pointers(uintptr_t start, uintptr_t end, uintptr_t val) {
    std::vector<uintptr_t> res;
    const size_t CHUNK = 4096;
    std::vector<unsigned char> buf(CHUNK);
    for (uintptr_t a = start; a < end; a += CHUNK) {
        size_t sz = CHUNK;
        if (a + sz > end) sz = end - a;
        if (!reader_read(a, buf.data(), sz)) continue;
        for (size_t i = 0; i + 8 <= sz; i += 8) {
            uint64_t v;
            memcpy(&v, buf.data() + i, 8);
            if ((uintptr_t)v == val) res.push_back(a + i);
        }
    }
    return res;
}

// ---- чтение Transform ----
struct Vec3 { float x, y, z; };

static bool resolve_transform(uintptr_t managed_tf, uintptr_t& hierarchy, int32_t& index) {
    uintptr_t native_tf = 0;
    if (!rd(managed_tf + 0x10, native_tf) || native_tf < 0x10000) return false;
    auto try_pair = [&](uintptr_t h_off, uintptr_t i_off) -> bool {
        uintptr_t h = 0; int32_t idx = -1;
        if (!rd(native_tf + h_off, h) || h < 0x10000) return false;
        if (!rd(native_tf + i_off, idx) || idx < 0 || idx > 8192) return false;
        hierarchy = h; index = idx; return true;
    };
    return try_pair(0x28, 0x30) || try_pair(0x38, 0x40);
}

static Vec3 read_transform_pos(uintptr_t managed_tf) {
    Vec3 zero{0,0,0};
    uintptr_t hierarchy = 0; int32_t index = -1;
    if (!resolve_transform(managed_tf, hierarchy, index)) return zero;
    uintptr_t local_transforms = 0, parent_indices = 0;
    if (!rd(hierarchy + 0x18, local_transforms) || !local_transforms) return zero;
    if (!rd(hierarchy + 0x20, parent_indices) || !parent_indices) return zero;

    struct TMatrix { float pos[4]; float rot[4]; float scale[4]; };
    TMatrix cur{};
    if (!reader_read(local_transforms + (uintptr_t)index * sizeof(TMatrix), &cur, sizeof(TMatrix))) return zero;
    float res[3] = {cur.pos[0], cur.pos[1], cur.pos[2]};
    int32_t parent = -1;
    if (!rd(parent_indices + (uintptr_t)index * 4, parent)) return {res[0], res[1], res[2]};

    for (int depth = 0; depth < 64 && parent >= 0 && parent <= 8192; ++depth) {
        TMatrix pm{};
        if (!reader_read(local_transforms + (uintptr_t)parent * sizeof(TMatrix), &pm, sizeof(TMatrix))) break;
        float sx = res[0] * pm.scale[0], sy = res[1] * pm.scale[1], sz = res[2] * pm.scale[2];
        float qx = pm.rot[0], qy = pm.rot[1], qz = pm.rot[2], qw = pm.rot[3];
        float tx = 2.0f * (qy * sz - qz * sy);
        float ty = 2.0f * (qz * sx - qx * sz);
        float tz = 2.0f * (qx * sy - qy * sx);
        res[0] = pm.pos[0] + sx + qw * tx + (qy * tz - qz * ty);
        res[1] = pm.pos[1] + sy + qw * ty + (qz * tx - qx * tz);
        res[2] = pm.pos[2] + sz + qw * tz + (qx * ty - qy * tx);
        int32_t next = -1;
        if (!rd(parent_indices + (uintptr_t)parent * 4, next)) break;
        parent = next;
    }
    if (!std::isfinite(res[0]) || !std::isfinite(res[1]) || !std::isfinite(res[2])) return zero;
    return {res[0], res[1], res[2]};
}

// ---- проекция ----
static bool world_to_screen(const float vp[16], float sw, float sh, Vec3 w, float& sx, float& sy, float& depth) {
    float wv = vp[3]*w.x + vp[7]*w.y + vp[11]*w.z + vp[15];
    if (wv < 0.01f || !std::isfinite(wv)) return false;
    float x = vp[0]*w.x + vp[4]*w.y + vp[8]*w.z + vp[12];
    float y = vp[1]*w.x + vp[5]*w.y + vp[9]*w.z + vp[13];
    float ndc_x = x / wv, ndc_y = y / wv;
    sx = (sw * 0.5f) * (1.0f + ndc_x);
    sy = (sh * 0.5f) * (1.0f - ndc_y);
    depth = wv;
    return true;
}

// ---- глобальные кэши ----
static uintptr_t g_world = 0;
static uintptr_t g_cam_native = 0;
static float g_vp[16]{};

// упрощённый поиск ClientWorld и камеры
static void find_world_and_cam() {
    if (!g_unity) return;
    if (!g_cam_native) {
        uintptr_t sa_class = 0;
        if (rd(g_unity + RVA_STEAM_TYPEINFO, sa_class) && sa_class) {
            uintptr_t statics = 0, singleton = 0, main_cam = 0, nat = 0;
            if (rd(sa_class + 0x118, statics) && statics &&
                rd(statics, singleton) && singleton &&
                rd(singleton + OFF_STEAM_CAM, main_cam) && main_cam &&
                rd(main_cam + 0x10, nat) && nat) {
                g_cam_native = nat;
                LOGI("cam found via SteamAudio: 0x%lx", (unsigned long)nat);
            }
        }
    }
    if (!g_cam_native) {
        uintptr_t cam_class = 0;
        if (rd(g_unity + RVA_CAM_TYPEINFO, cam_class) && cam_class) {
            // просканируем диапазон heap (упрощённо: первые 64 МБ от базы libunity)
            auto hits = scan_pointers(g_unity, g_unity + 0x4000000, cam_class);
            for (auto p : hits) {
                uintptr_t nat = 0;
                if (!rd(p + 0x10, nat) || !nat) continue;
                float v[16]{}, pr[16]{};
                if (!reader_read(nat + OFF_CAM_VIEW, v, sizeof(v))) continue;
                if (!reader_read(nat + OFF_CAM_PROJ, pr, sizeof(pr))) continue;
                bool ok = true;
                for (int i = 0; i < 16; ++i) if (!std::isfinite(v[i]) || !std::isfinite(pr[i])) { ok = false; break; }
                if (ok && pr[11] < -0.5f && fabs(pr[0]) > 0.1f) { g_cam_native = nat; LOGI("cam found: 0x%lx", (unsigned long)nat); break; }
            }
        }
    }
}

static bool read_vp() {
    if (!g_cam_native) return false;
    float v[16]{}, p[16]{};
    if (!reader_read(g_cam_native + OFF_CAM_VIEW, v, sizeof(v))) return false;
    if (!reader_read(g_cam_native + OFF_CAM_PROJ, p, sizeof(p))) return false;
    for (int i = 0; i < 16; ++i) if (!std::isfinite(v[i]) || !std::isfinite(p[i])) return false;
    if (fabs(p[11]) < 0.5f || fabs(p[0]) < 0.05f || fabs(p[5]) < 0.05f) return false;
    for (int col = 0; col < 4; ++col)
        for (int row = 0; row < 4; ++row)
            g_vp[col*4+row] = p[0*4+row]*v[col*4+0] + p[1*4+row]*v[col*4+1] + p[2*4+row]*v[col*4+2] + p[3*4+row]*v[col*4+3];
    return true;
}

// ---- JNI ----
extern "C" JNIEXPORT jint JNICALL
Java_com_fatalium_app_MainActivity_nativeStart(JNIEnv* env, jobject, jstring pkgStr, jstring readerPath) {
    const char* pkg = env->GetStringUTFChars(pkgStr, nullptr);
    const char* rpath = env->GetStringUTFChars(readerPath, nullptr);
    g_pid = find_pid(pkg);
    env->ReleaseStringUTFChars(pkgStr, pkg);
    if (g_pid <= 0) { env->ReleaseStringUTFChars(readerPath, rpath); return -1; }

    g_unity = find_base(g_pid, "libunity.so");
    if (!g_unity) { env->ReleaseStringUTFChars(readerPath, rpath); return -2; }

    if (!reader_start(rpath, g_pid)) { env->ReleaseStringUTFChars(readerPath, rpath); return -3; }
    env->ReleaseStringUTFChars(readerPath, rpath);

    g_running = true;
    LOGI("started pid=%d unity=0x%lx", g_pid, (unsigned long)g_unity);
    return 0;
}

extern "C" JNIEXPORT void JNICALL
Java_com_fatalium_app_MainActivity_nativeStop(JNIEnv*, jobject) {
    g_running = false;
    if (g_r_fd_in >= 0) { write(g_r_fd_in, "Q\n", 2); close(g_r_fd_in); g_r_fd_in = -1; }
    if (g_r_fd_out >= 0) { close(g_r_fd_out); g_r_fd_out = -1; }
    if (g_r_pid > 0) { kill(g_r_pid, SIGTERM); g_r_pid = -1; }
}

// Возвращает массив float[7]: {left, top, right, bottom, team, dist, flags}
// Простой вариант: ищем игроков, читая feet/head из трансформов через world.
// (Упрощённо — пока находит игроков по world и читает only feet/head; полноценный net_reader — отдельный шаг.)
extern "C" JNIEXPORT jobjectArray JNICALL
Java_com_fatalium_app_MainActivity_nativeGetEsp(JNIEnv* env, jobject) {
    std::vector<std::vector<float>> out;
    if (g_running && g_unity) {
        find_world_and_cam();
        if (g_cam_native && read_vp()) {
            // Временная заглушка: реальное чтение world/players будет в следующем шаге.
            // Здесь можно читать world через net-хелпер и добавлять боксы.
        }
    }
    jclass floatArr = env->FindClass("[F");
    jobjectArray arr = env->NewObjectArray((jsize)out.size(), floatArr, nullptr);
    for (size_t i = 0; i < out.size(); ++i) {
        jfloatArray fa = env->NewFloatArray((jsize)out[i].size());
        env->SetFloatArrayRegion(fa, 0, (jsize)out[i].size(), out[i].data());
        env->SetObjectArrayElement(arr, (jsize)i, fa);
        env->DeleteLocalRef(fa);
    }
    return arr;
}
