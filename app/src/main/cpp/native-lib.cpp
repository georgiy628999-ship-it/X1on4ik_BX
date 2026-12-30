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
#include <sys/wait.h>

#define LOG_TAG "X1on4ik"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

static int g_pid = -1;
static uintptr_t g_unity = 0;
static volatile bool g_running = false;

// --- su-хелпер reader ---
static int g_r_fd_in = -1, g_r_fd_out = -1;
static pid_t g_r_pid = -1;

static bool reader_start(const char* reader_path, int pid) {
    int in_pipe[2], out_pipe[2];
    if (pipe(in_pipe) || pipe(out_pipe)) return false;
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "su -c '%s %d'", reader_path, pid);
    pid_t p = fork();
    if (p == 0) {
        dup2(in_pipe[0], STDIN_FILENO);
        dup2(out_pipe[1], STDOUT_FILENO);
        close(in_pipe[0]); close(in_pipe[1]);
        close(out_pipe[0]); close(out_pipe[1]);
        execl("/system/bin/sh", "sh", "-c", cmd, nullptr);
        _exit(127);
    }
    close(in_pipe[0]); close(out_pipe[1]);
    g_r_fd_in = in_pipe[1];
    g_r_fd_out = out_pipe[0];
    g_r_pid = p;
    return true;
}

static bool reader_read(uintptr_t addr, void* dst, size_t len) {
    if (g_r_fd_in < 0) return false;
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "R %llx %zu\n", (unsigned long long)addr, len);
    if (write(g_r_fd_in, cmd, strlen(cmd)) <= 0) return false;
    char hdr[64];
    size_t got = 0;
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

// --- поиск PID и базы ---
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
    LOGI("started: pid=%d unity=0x%lx", g_pid, (unsigned long)g_unity);
    return 0;
}

extern "C" JNIEXPORT void JNICALL
Java_com_fatalium_app_MainActivity_nativeStop(JNIEnv*, jobject) {
    g_running = false;
    if (g_r_fd_in >= 0) { write(g_r_fd_in, "Q\n", 2); close(g_r_fd_in); g_r_fd_in = -1; }
    if (g_r_fd_out >= 0) { close(g_r_fd_out); g_r_fd_out = -1; }
    if (g_r_pid > 0) { kill(g_r_pid, SIGTERM); g_r_pid = -1; }
}

// ВРЕМЕННО: возвращаем пустой массив (ESP ещё не считаем — следующий шаг)
extern "C" JNIEXPORT jobjectArray JNICALL
Java_com_fatalium_app_MainActivity_nativeGetEsp(JNIEnv* env, jobject) {
    jclass floatArr = env->FindClass("[F");
    return env->NewObjectArray(0, floatArr, nullptr);
}
