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

static const uintptr_t RVA_YJF_TYPEINFO   = 0xD048D30;
static const uintptr_t RVA_CAM_TYPEINFO   = 0xD0310F8;
static const uintptr_t RVA_STEAM_TYPEINFO = 0xD03C980;
static const uintptr_t OFF_CAM_VIEW       = 0x70;
static const uintptr_t OFF_CAM_PROJ       = 0xB0;
static const uintptr_t OFF_STEAM_CAM      = 0x108;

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

static int find_pid(const char* pkg) {
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "su -c 'pidof %s'", pkg);
    FILE* f = popen(cmd, "r");
    if (!f) return -1;
    int pid = -1;
    if (fscanf(f, "%d", &pid) != 1) pid = -1;
    pclose(f);
    return pid;
}

static uintptr_t find_base(int pid, const char* module) {
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "su -c 'grep %s /proc/%d/maps | head -n1'", module, pid);
    FILE* f = popen(cmd, "r");
    if (!f) return 0;
    char line[512]; uintptr_t base = 0;
    if (fgets(line, sizeof(line), f)) base = strtoull(line, nullptr, 16);
    pclose(f);
    return base;
}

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

// ---- Layout (из net_world.h) ----
struct Layout {
    uint32_t apr_world = 0x20;
    uint32_t rxc_manager = 0x40;
    uint32_t zvf_manager = 0x50;
    uint32_t ymu_registry = 0x30;
    uint32_t pgg_objects = 0x18;
    uint32_t gkb_array = 0x10, gkb_count = 0x18;
    uint32_t afd_id = 0x10;
    uint32_t afd_components = 0x28;
    uint32_t kuc_list = 0x10;
    uint32_t list_items = 0x10, list_size = 0x18;
    uint32_t array_length = 0x18, array_data = 0x20;
    uint32_t rxc_history = 0x30, foc_ring = 0x10, cwk_array = 0x18;
    uint32_t wst_tick = 0x18, wst_actors = 0x28, zit_array = 0x10, zit_count = 0x18;
    uint32_t kvu_id = 0x13, kvu_account = 0x18, kvu_props = 0x28;
    uint32_t klass_name = 0x60;
    uint32_t string_length = 0x10, string_chars = 0x14;
};
static Layout L;

struct Vec3 { float x, y, z; };

static bool plausible(uint64_t p) { return (p & 0x00FFFFFFFFFFFFFFull) >= 0x10000 && (p & 7) == 0; }

static bool read_ptr(uintptr_t a, uintptr_t& v) {
    uint64_t x = 0; if (!rd(a, x) || !plausible(x)) return false; v = (uintptr_t)x; return true;
}
static bool read_cstr(uintptr_t a, std::string& s, size_t max = 40) {
    s.clear(); char buf[64]; if (max > sizeof buf) max = sizeof buf;
    if (!reader_read(a, buf, max)) return false;
    for (size_t i = 0; i < max; ++i) {
        if (buf[i] == 0) return !s.empty();
        unsigned char u = (unsigned char)buf[i];
        if (u < 0x20 || u > 0x7E) return false;
        s += buf[i];
    }
    return false;
}
static bool class_name(uintptr_t obj, std::string& out) {
    uintptr_t klass = 0; uint64_t name = 0;
    if (!read_ptr(obj, klass) || !rd(klass + L.klass_name, name) || (name & 0x00FFFFFFFFFFFFFFull) < 0x10000) return false;
    return read_cstr((uintptr_t)name, out);
}
static bool read_managed_string(uintptr_t str_obj, std::string& out) {
    out.clear();
    int32_t len = 0;
    if (!plausible(str_obj) || !rd(str_obj + L.string_length, len) || len < 0 || len > 128) return false;
    std::vector<uint16_t> ch(len);
    if (len && !reader_read(str_obj + L.string_chars, ch.data(), len * 2)) return false;
    for (uint16_t c : ch) out += (c < 0x80) ? (char)c : '?';
    return true;
}

static bool all_objects(uintptr_t world, std::vector<uintptr_t>& out) {
    out.clear();
    std::string wc;
    if (!class_name(world, wc)) return false;
    uintptr_t mgr = 0, reg = 0, list = 0, arr = 0;
    uint32_t moff = (wc == "zvf") ? L.zvf_manager : L.rxc_manager;
    if (!read_ptr(world + moff, mgr)) return false;
    if (!read_ptr(mgr + L.ymu_registry, reg)) return false;
    if (!read_ptr(reg + L.pgg_objects, list)) return false;
    int32_t count = 0; uint64_t alen = 0;
    if (!read_ptr(list + L.gkb_array, arr) || !rd(list + L.gkb_count, count)) return false;
    if (!rd(arr + L.array_length, alen)) return false;
    if (count < 0 || (uint64_t)count > alen || count > 4096) return false;
    std::vector<uint64_t> el(count);
    if (count && !reader_read(arr + L.array_data, el.data(), count * 8)) return false;
    for (uint64_t p : el) if (plausible(p)) out.push_back((uintptr_t)p);
    return true;
}

struct NetId { uint32_t raw; uint8_t owner, type; uint16_t instance; };
static bool net_id(uintptr_t afd, NetId& id) {
    uint8_t b[8];
    if (!reader_read(afd + L.afd_id, b, 8)) return false;
    id.raw = b[0] | b[1]<<8 | b[2]<<16 | b[3]<<24;
    id.owner = b[4]; id.type = b[5]; id.instance = b[6] | b[7]<<8;
    return true;
}
struct Comp { uintptr_t obj; std::string cls; };
static bool net_object(uintptr_t afd, NetId& id, std::vector<Comp>& comps) {
    comps.clear();
    if (!net_id(afd, id)) return false;
    uintptr_t store = 0, list = 0, items = 0; int32_t size = 0; uint64_t alen = 0;
    if (!read_ptr(afd + L.afd_components, store) || !read_ptr(store + L.kuc_list, list)) return false;
    if (!read_ptr(list + L.list_items, items) || !rd(list + L.list_size, size)) return false;
    if (size < 0 || size > 64 || !rd(items + L.array_length, alen) || (uint64_t)size > alen) return false;
    std::vector<uint64_t> el(size);
    if (size && !reader_read(items + L.array_data, el.data(), size * 8)) return false;
    for (uint64_t p : el) {
        Comp c; c.obj = p;
        if (!plausible(p) || !class_name(p, c.cls)) continue;
        comps.push_back(std::move(c));
    }
    return true;
}

static bool latest_actors(uintptr_t world, std::vector<uintptr_t>& kvus, uint32_t* tick) {
    kvus.clear();
    uintptr_t foc = 0, ring = 0, arr = 0; uint64_t alen = 0;
    if (!read_ptr(world + L.rxc_history, foc) || !read_ptr(foc + L.foc_ring, ring) || !read_ptr(ring + L.cwk_array, arr)) return false;
    if (!rd(arr + L.array_length, alen) || alen == 0 || alen > 256) return false;
    std::vector<uint64_t> el(alen);
    if (!reader_read(arr + L.array_data, el.data(), alen * 8)) return false;
    uintptr_t best = 0; uint32_t best_tick = 0;
    for (uint64_t p : el) {
        uint32_t t = 0;
        if (!plausible(p) || !rd((uintptr_t)p + L.wst_tick, t)) continue;
        if (!best || (int32_t)(t - best_tick) > 0) { best = (uintptr_t)p; best_tick = t; }
    }
    if (!best) return false;
    uintptr_t zit = 0, items = 0; int32_t count = 0;
    if (!read_ptr(best + L.wst_actors, zit) || !read_ptr(zit + L.zit_array, items) || !rd(zit + L.zit_count, count)) return false;
    if (!rd(items + L.array_length, alen) || count < 0 || (uint64_t)count > alen || count > 64) return false;
    std::vector<uint64_t> ac(count);
    if (count && !reader_read(items + L.array_data, ac.data(), count * 8)) return false;
    for (uint64_t p : ac) if (plausible(p)) kvus.push_back((uintptr_t)p);
    if (tick) *tick = best_tick;
    return true;
}

// ---- Transform ----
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

static uintptr_t g_world = 0;
static uintptr_t g_cam_native = 0;
static float g_vp[16]{};
static float g_sw = 0, g_sh = 0;

static void find_cam() {
    if (g_cam_native || !g_unity) return;
    uintptr_t sa_class = 0;
    if (rd(g_unity + RVA_STEAM_TYPEINFO, sa_class) && sa_class) {
        uintptr_t statics = 0, singleton = 0, main_cam = 0, nat = 0;
        if (rd(sa_class + 0x118, statics) && statics &&
            rd(statics, singleton) && singleton &&
            rd(singleton + OFF_STEAM_CAM, main_cam) && main_cam &&
            rd(main_cam + 0x10, nat) && nat) {
            g_cam_native = nat;
            LOGI("cam found: 0x%lx", (unsigned long)nat);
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

// Возвращает массив float[6]: {left, top, right, bottom, team, dist}
extern "C" JNIEXPORT jobjectArray JNICALL
Java_com_fatalium_app_MainActivity_nativeGetEsp(JNIEnv* env, jobject) {
    std::vector<std::vector<float>> out;
    if (g_running && g_unity) {
        find_cam();
        if (g_cam_native && read_vp() && g_world) {
            // найдём local id и team
            std::vector<uintptr_t> kvus; uint32_t tick = 0;
            uint8_t local_id = 0, local_team = 0;
            if (latest_actors(g_world, kvus, &tick)) {
                // local id ищем по совпадению? Упрощённо: берём первого с hp>0 и не local — пока не различаем.
                // Для начала просто рисуем всех, team=0.
            }
            std::vector<uintptr_t> objs;
            if (all_objects(g_world, objs)) {
                for (uintptr_t o : objs) {
                    NetId id; std::vector<Comp> comps;
                    if (!net_object(o, id, comps) || id.type != 1 || id.owner == 0) continue;
                    uintptr_t gkg = 0, boe = 0, nlo = 0;
                    for (auto& c : comps) {
                        if (c.cls == "wag") gkg = c.obj;
                        else if (c.cls == "cjs") boe = c.obj;
                        else if (c.cls == "ydk") nlo = c.obj;
                    }
                    if (!gkg) continue;
                    uintptr_t feet_tf = 0, head_tf = 0;
                    if (!read_ptr(gkg + 0x28, feet_tf) || !read_ptr(gkg + 0x30, head_tf)) continue;
                    Vec3 feet = read_transform_pos(feet_tf);
                    Vec3 head = read_transform_pos(head_tf);
                    if (feet.x == 0 && feet.y == 0 && feet.z == 0) continue;
                    if (head.x == 0 && head.y == 0 && head.z == 0) head = {feet.x, feet.y + 1.7f, feet.z};
                    float fx, fy, fz, hx, hy, hz;
                    if (!world_to_screen(g_vp, g_sw, g_sh, feet, fx, fy, fz)) continue;
                    if (!world_to_screen(g_vp, g_sw, g_sh, head, hx, hy, hz)) continue;
                    float left = fmin(hx, fx), right = fmax(hx, fx);
                    float top = fmin(hy, fy), bottom = fmax(hy, fy);
                    if (right - left < 1 || bottom - top < 1) continue;
                    float dist = sqrtf((feet.x*feet.x)+(feet.y*feet.y)+(feet.z*feet.z));
                    // hp/team можно достать из nlo (ydk): hp @+0x10, team из latest_actors (пока 0)
                    int hp = 100;
                    if (nlo) { uint16_t h = 100; if (rd(nlo + 0x10, h)) hp = h; }
                    out.push_back({left, top, right, bottom, 0.0f, dist});
                }
            }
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

extern "C" JNIEXPORT void JNICALL
Java_com_fatalium_app_MainActivity_nativeSetScreen(JNIEnv*, jobject, jfloat w, jfloat h) {
    g_sw = w; g_sh = h;
}

extern "C" JNIEXPORT void JNICALL
Java_com_fatalium_app_MainActivity_nativeSetWorld(JNIEnv*, jobject, jlong w) {
    g_world = (uintptr_t)w;
}
