// ─────────────────────────────────────────────────────────────────────────────
// logger.cpp — подсистема логирования
//
// Пишет в stderr. Уровни: ERROR, WARN, INFO, DEBUG.
// Уровень задаётся переменной окружения VOGL_LOG_LEVEL (0-3).
// Вызовы Vulkan-функций логируются при VOGL_LOG_CALLS=1.
// ─────────────────────────────────────────────────────────────────────────────

#include "vogl_common.hpp"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <ctime>

// ─── Уровни логирования ───────────────────────────────────────────────────

enum class LogLevel : int {
    Error = 0,
    Warn  = 1,
    Info  = 2,
    Debug = 3,
};

static LogLevel g_log_level = LogLevel::Info;
static bool     g_log_calls = false;
static bool     g_log_init  = false;

static void log_init() {
    if (g_log_init) return;
    g_log_init = true;

    const char* level_str = getenv("VOGL_LOG_LEVEL");
    if (level_str) {
        int lv = atoi(level_str);
        if (lv >= 0 && lv <= 3)
            g_log_level = static_cast<LogLevel>(lv);
    }

    const char* calls_str = getenv("VOGL_LOG_CALLS");
    if (calls_str)
        g_log_calls = (atoi(calls_str) != 0);
}

// ─── Метка времени для строки лога ───────────────────────────────────────

static const char* timestamp_str() {
    static thread_local char buf[32];
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    snprintf(buf, sizeof(buf), "%6lu.%03lu",
             ts.tv_sec % 1000000UL,
             ts.tv_nsec / 1000000UL);
    return buf;
}

// ─── Строковое представление VkResult ────────────────────────────────────

const char* vogl_vkresult_str(VkResult r) {
    switch (r) {
#define CASE(x) case x: return #x
        CASE(VK_SUCCESS);
        CASE(VK_NOT_READY);
        CASE(VK_TIMEOUT);
        CASE(VK_EVENT_SET);
        CASE(VK_EVENT_RESET);
        CASE(VK_INCOMPLETE);
        CASE(VK_ERROR_OUT_OF_HOST_MEMORY);
        CASE(VK_ERROR_OUT_OF_DEVICE_MEMORY);
        CASE(VK_ERROR_INITIALIZATION_FAILED);
        CASE(VK_ERROR_DEVICE_LOST);
        CASE(VK_ERROR_MEMORY_MAP_FAILED);
        CASE(VK_ERROR_LAYER_NOT_PRESENT);
        CASE(VK_ERROR_EXTENSION_NOT_PRESENT);
        CASE(VK_ERROR_FEATURE_NOT_PRESENT);
        CASE(VK_ERROR_INCOMPATIBLE_DRIVER);
        CASE(VK_ERROR_TOO_MANY_OBJECTS);
        CASE(VK_ERROR_FORMAT_NOT_SUPPORTED);
        CASE(VK_ERROR_FRAGMENTED_POOL);
        CASE(VK_ERROR_SURFACE_LOST_KHR);
        CASE(VK_ERROR_NATIVE_WINDOW_IN_USE_KHR);
        CASE(VK_SUBOPTIMAL_KHR);
        CASE(VK_ERROR_OUT_OF_DATE_KHR);
        CASE(VK_ERROR_VALIDATION_FAILED_EXT);
        CASE(VK_ERROR_UNKNOWN);
#undef CASE
        default: return "VK_RESULT_UNKNOWN";
    }
}

// ─── Публичный API ───────────────────────────────────────────────────────

void vogl_log_call(const char* func_name) {
    log_init();
    if (!g_log_calls) return;
    fprintf(stderr, "[VOGL CALL %s] %s\n", timestamp_str(), func_name);
}

void vogl_log_error(const char* func, const char* file, int line, VkResult result) {
    log_init();
    fprintf(stderr, "[VOGL ERROR %s] %s (%s:%d) → %s\n",
            timestamp_str(), func, file, line, vogl_vkresult_str(result));
    fflush(stderr);
}

void vogl_log_warn(const char* fmt, ...) {
    log_init();
    if (g_log_level < LogLevel::Warn) return;
    fprintf(stderr, "[VOGL WARN  %s] ", timestamp_str());
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

void vogl_log_info(const char* fmt, ...) {
    log_init();
    if (g_log_level < LogLevel::Info) return;
    fprintf(stderr, "[VOGL INFO  %s] ", timestamp_str());
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

void vogl_log_debug(const char* fmt, ...) {
    log_init();
    if (g_log_level < LogLevel::Debug) return;
    fprintf(stderr, "[VOGL DEBUG %s] ", timestamp_str());
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}
