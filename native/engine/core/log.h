#pragma once

// Portable logging shim so the core engine does not depend on Android.
// Android gets logcat; every other platform gets stderr.

#if defined(__ANDROID__)
#include <android/log.h>
#define ENGINE_LOGE(tag, ...) __android_log_print(ANDROID_LOG_ERROR, tag, __VA_ARGS__)
#define ENGINE_LOGW(tag, ...) __android_log_print(ANDROID_LOG_WARN, tag, __VA_ARGS__)
#define ENGINE_LOGI(tag, ...) __android_log_print(ANDROID_LOG_INFO, tag, __VA_ARGS__)
#else
#include <cstdio>
#define ENGINE_LOGE(tag, ...)                              \
    do {                                                   \
        std::fprintf(stderr, "E/%s: ", tag);               \
        std::fprintf(stderr, __VA_ARGS__);                 \
        std::fputc('\n', stderr);                          \
    } while (0)
#define ENGINE_LOGW(tag, ...) ENGINE_LOGE(tag, __VA_ARGS__)
#define ENGINE_LOGI(tag, ...)                              \
    do {                                                   \
        if (std::getenv("CW_VERBOSE")) {                   \
            std::fprintf(stderr, "I/%s: ", tag);           \
            std::fprintf(stderr, __VA_ARGS__);             \
            std::fputc('\n', stderr);                      \
        }                                                  \
    } while (0)
#include <cstdlib>
#endif
