#include <jni.h>
#include <android/log.h>
#include <string>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <sys/stat.h>

#define LOG_TAG "X1on4ik"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

static volatile bool g_running = false;
static int g_pid = -1;
static uintptr_t g_il2cpp_base = 0;

static int find_pid(const char* pkg) {
    DIR* d = opendir("/proc");
    if (!d) return -1;
    struct dirent* e;
    int pid = -1;
    while ((e = readdir(d))) {
        if (e->d_type != DT_DIR) continue;
        if (!isdigit((unsigned char)e->d_name[0])) continue;
        char path[128];
        snprintf(path, sizeof(path), "/proc/%s/cmdline", e->d_name);
        FILE* f = fopen(path, "r");
        if (!f) continue;
        char buf[256] = {0};
        fread(buf, 1, sizeof(buf) - 1, f);
        fclose(f);
        if (strstr(buf, pkg)) { pid = atoi(e->d_name); break; }
    }
    closedir(d);
    return pid;
}

static uintptr_t find_module_base(int pid, const char* module) {
    char path[64];
    snprintf(path, sizeof(path), "/proc/%d/maps", pid);
    FILE* f = fopen(path, "r");
    if (!f) return 0;
    char line[512];
    uintptr_t base = 0;
    while (fgets(line, sizeof(line), f)) {
        if (strstr(line, module)) {
            base = strtoull(line, nullptr, 16);
            break;
        }
    }
    fclose(f);
    return base;
}

extern "C"
JNIEXPORT jint JNICALL
Java_com_fatalium_app_MainActivity_nativeStart(JNIEnv* env, jobject, jstring pkgStr) {
    const char* pkg = env->GetStringUTFChars(pkgStr, nullptr);
    g_pid = find_pid(pkg);
    env->ReleaseStringUTFChars(pkgStr, pkg);

    if (g_pid < 0) { LOGE("PID not found"); return -1; }

    g_il2cpp_base = find_module_base(g_pid, "libil2cpp.so");
    if (!g_il2cpp_base) { LOGE("libil2cpp.so not found"); return -2; }

    LOGI("PID=%d il2cpp_base=0x%lx", g_pid, (unsigned long)g_il2cpp_base);
    g_running = true;
    return 0;
}

extern "C"
JNIEXPORT void JNICALL
Java_com_fatalium_app_MainActivity_nativeStop(JNIEnv*, jobject) {
    g_running = false;
}
