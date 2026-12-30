//
//  Logger.h
//
//  Created by MJ (Ruit) on 1/1/19.
//

#ifndef Logger_h
#define Logger_h

#include <jni.h>
#include <android/log.h>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <unistd.h>

enum LogType {
    oDEBUG = 3,
    oERROR = 6,
    oINFO  = 4,
    oWARN  = 5
};

#define TAG OBFUSCATE("R3D NETWORK ID")

#define LOGD(...) ((void)__android_log_print(oDEBUG, TAG, __VA_ARGS__))
#define LOGE(...) ((void)__android_log_print(oERROR, TAG, __VA_ARGS__))
#define LOGI(...) ((void)__android_log_print(oINFO,  TAG, __VA_ARGS__))
#define LOGW(...) ((void)__android_log_print(oWARN,  TAG, __VA_ARGS__))

// Intensive diagnostic logger: logcat + append to
// /storage/emulated/0/Documents/sparta_native_log.txt (flushed per call
// so lines survive a native crash). Use only at key lifecycle points
// or throttled counters -- it does file IO.
namespace SpartaFileLog {
inline void Write(int prio, const char* fmt, ...) {
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    __android_log_print(prio, "SpartaNative", "%s", msg);
    static std::mutex m;
    std::lock_guard<std::mutex> lk(m);
    static const char* kPaths[] = {
        "/storage/emulated/0/Documents/sparta_native_log.txt",
        "/storage/emulated/0/sparta_native_log.txt",
        "/sdcard/Documents/sparta_native_log.txt",
        "/sdcard/sparta_native_log.txt",
    };
    FILE* f = nullptr;
    for (const char* p : kPaths) {
        f = fopen(p, "a");
        if (f) break;
    }
    if (!f) return;
    char ts[32];
    time_t now = time(nullptr);
    struct tm tmv;
    localtime_r(&now, &tmv);
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tmv);
    fprintf(f, "%s [pid=%d] %s\n", ts, static_cast<int>(getpid()), msg);
    fclose(f);
}
} // namespace SpartaFileLog

#define SPLOGD(...) SpartaFileLog::Write(oDEBUG, __VA_ARGS__)
#define SPLOGE(...) SpartaFileLog::Write(oERROR, __VA_ARGS__)
#define SPLOGI(...) SpartaFileLog::Write(oINFO,  __VA_ARGS__)
#define SPLOGW(...) SpartaFileLog::Write(oWARN,  __VA_ARGS__)

#endif /* Logger_h */
