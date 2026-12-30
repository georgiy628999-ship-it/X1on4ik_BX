#include <jni.h>
#include <android/log.h>
#include <string>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <fcntl.h>

#define LOG_TAG "X1on4ik"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

static volatile bool g_running = false;
static volatile bool g_wh_enabled = false;
static int g_pid = -1;
static uintptr_t g_unity_base = 0;

static int find_pid(const char* pkg) {
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "su -c pidof %s", pkg);
    FILE* f = popen(cmd, "r");
    if (!f) return -1;
    int pid = -1;
    if (fscanf(f, "%d", &pid) != 1) pid = -1;
    pclose(f);
    return pid;
}

static uintptr_t find_module_base(int pid, const char* module) {
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "su -c \"cat /proc/%d/maps\"", pid);
    FILE* f = popen(cmd, "r");
    if (!f) return 0;
    char line[1024];
    uintptr_t base = 0;
    while (fgets(line, sizeof(line), f)) {
        if (strstr(line, module)) {
            base = strtoull(line, nullptr, 16);
            break;
        }
    }
    pclose(f);
    return base;
}

extern "C"
JNIEXPORT jint JNICALL
Java_com_fatalium_app_MainActivity_nativeStart(JNIEnv* env, jobject, jstring pkgStr) {
    const char* pkg = env->GetStringUTFChars(pkgStr, nullptr);
    g_pid = find_pid(pkg);
    env->ReleaseStringUTFChars(pkgStr, pkg);

    if (g_pid <= 0) { LOGE("PID not found"); return -1; }

    g_unity_base = find_module_base(g_pid, "libunity.so");
    if (!g_unity_base) { LOGE("libunity.so not found"); return -2; }

    LOGI("PID=%d libunity=0x%lx", g_pid, (unsigned long)g_unity_base);
    g_running = true;
    return 0;
}

extern "C"
JNIEXPORT void JNICALL
Java_com_fatalium_app_MainActivity_nativeStop(JNIEnv*, jobject) {
    g_running = false;
    g_wh_enabled = false;
}

extern "C"
JNIEXPORT void JNICALL
Java_com_fatalium_app_MainActivity_nativeSetWh(JNIEnv*, jobject, jboolean enabled) {
    g_wh_enabled = enabled;
    LOGI("WH %s", enabled ? "ON" : "OFF");
}
