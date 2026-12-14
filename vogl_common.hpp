#pragma once

// ─────────────────────────────────────────────────────────────────────────────
// vogl_common.hpp — общие заголовки, макросы и вспомогательные функции VOGL
// ─────────────────────────────────────────────────────────────────────────────

#ifndef VK_USE_PLATFORM_XLIB_KHR
#define VK_USE_PLATFORM_XLIB_KHR
#endif
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <vulkan/vk_icd.h>

// OpenGL + GLX
#ifndef GL_GLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES
#endif
#ifndef GLX_GLXEXT_PROTOTYPES
#define GLX_GLXEXT_PROTOTYPES
#endif
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/glx.h>
#include <GL/glxext.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

// Xlib определяет макросы, конфликтующие с обычными именами.
#ifdef None
#undef None
#endif
#ifdef Always
#undef Always
#endif
#ifdef Success
#undef Success
#endif
#ifdef Status
#undef Status
#endif
#ifdef Bool
#undef Bool
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>
#include <pthread.h>

#define VOGL_EXPORT __attribute__((visibility("default")))

#define VOGL_DRIVER_VERSION VK_MAKE_VERSION(0, 2, 0)
#define VOGL_API_VERSION    VK_API_VERSION_1_1

// ─────────────────────────────────────────────────────────────────────────────
// Логирование (logger.cpp)
// ─────────────────────────────────────────────────────────────────────────────

void vogl_log_call(const char* func_name);
void vogl_log_error(const char* func, const char* file, int line, VkResult result);
void vogl_log_warn(const char* fmt, ...)  __attribute__((format(printf, 1, 2)));
void vogl_log_info(const char* fmt, ...)  __attribute__((format(printf, 1, 2)));
void vogl_log_debug(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
const char* vogl_vkresult_str(VkResult r);

// Возврат VkResult с логированием ошибки.
#define VK_RETURN(result) do {                              \
    VkResult _r = (result);                                 \
    if (_r != VK_SUCCESS && _r != VK_INCOMPLETE &&          \
        _r != VK_NOT_READY && _r != VK_TIMEOUT &&           \
        _r != VK_SUBOPTIMAL_KHR)                            \
        vogl_log_error(__func__, __FILE__, __LINE__, _r);   \
    return _r;                                              \
} while (0)

// ─────────────────────────────────────────────────────────────────────────────
// Handle helpers. На x86_64 все Vulkan handles — указатели; handle объекта
// VOGL совпадает с адресом его структуры.
// ─────────────────────────────────────────────────────────────────────────────

template <typename T, typename H>
inline T* vogl_from(H h) { return reinterpret_cast<T*>(h); }

template <typename H, typename T>
inline H vogl_to(T* p) { return reinterpret_cast<H>(p); }

// Объявление функции точки входа через тип PFN_vk*: гарантирует совпадение
// сигнатуры с Vulkan.  Использование: VOGL_DECL(CreateBuffer);
#define VOGL_DECL(name) \
    extern std::remove_pointer_t<PFN_vk##name> vogl_##name

// Приведение enum к строке для логов (минимальное).
inline uint32_t vogl_ceil_div(uint32_t a, uint32_t b) { return (a + b - 1) / b; }
inline uint64_t vogl_align_up(uint64_t v, uint64_t a) { return (v + a - 1) / a * a; }
inline uint32_t vogl_max_u32(uint32_t a, uint32_t b) { return a > b ? a : b; }
inline uint32_t vogl_mip_dim(uint32_t base, uint32_t level) {
    uint32_t v = base >> level;
    return v ? v : 1u;
}
