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

// Поиск PID через root: su -c pidof <package>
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

// База модуля из /proc/<pid>/maps (читаем через su, т.к. на Android 10+ прямой доступ запрещён)
static uintptr_t find_module_base(int pid, const char* module) {
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "su -c 'grep %s /proc/%d/maps | head -n1'", module, pid);
    FILE* f = popen(cmd, "r");
    if (!f) return 0;
    char line[512] = {0};
    uintptr_t base = 0;
    if (fgets(line, sizeof(line), f)) {
        base = strtoull(line, nullptr, 16);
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

    if (g_pid <= 0) {
        LOGE("PID not found (need root)");
        return -1;
    }

    g_il2cpp_base = find_module_base(g_pid, "libil2cpp.so");
    if (!g_il2cpp_base) {
        LOGE("libil2cpp.so not found");
        return -2;
    }

    LOGI("PID=%d il2cpp_base=0x%lx", g_pid, (unsigned long)g_il2cpp_base);
    g_running = true;
    return 0;
}

extern "C"
JNIEXPORT void JNICALL
Java_com_fatalium_app_MainActivity_nativeStop(JNIEnv*, jobject) {
    g_running = false;
}
