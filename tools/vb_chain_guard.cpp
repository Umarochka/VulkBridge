// vb_chain_guard.so — LD_PRELOAD-shim перед Vulkan Loader.
// Перехватывает vkCreateDevice (прямой символ, vkGetInstanceProcAddr и dlsym),
// печатает pNext-цепочку VkDeviceCreateInfo и, если в ней есть повтор адреса
// (A -> B -> A), на время вызова loader'а обнуляет pNext последнего уникального
// узла, а после возврата восстанавливает исходное значение. Все уникальные
// структуры остаются в цепочке — меняется только недопустимая ссылка назад.
// VB_CHAIN_GUARD=log — только диагностика без исправления.
#include "../vb_pnext.hpp"
#include <dlfcn.h>
#include <cstdlib>
#include <cstring>

namespace {
using PFN_dlsym_t = void* (*)(void*, const char*);

PFN_dlsym_t real_dlsym() {
    static PFN_dlsym_t p = reinterpret_cast<PFN_dlsym_t>(dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.34"));
    if (!p) p = reinterpret_cast<PFN_dlsym_t>(dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.2.5"));
    return p;
}
void* loader_sym(const char* name) {
    void* f = real_dlsym()(RTLD_NEXT, name);
    if (!f) {
        static void* h = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_GLOBAL);
        if (h) f = real_dlsym()(h, name);
    }
    return f;
}
PFN_vkCreateDevice g_next_create = nullptr;
}  // namespace

extern "C" {
VKAPI_ATTR VkResult VKAPI_CALL vkCreateDevice(VkPhysicalDevice pd, const VkDeviceCreateInfo* ci,
                                              const VkAllocationCallbacks* a, VkDevice* out);
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance inst, const char* name);
}

static VkResult guarded_create(VkPhysicalDevice pd, const VkDeviceCreateInfo* ci,
                               const VkAllocationCallbacks* a, VkDevice* out) {
    if (!g_next_create) g_next_create = reinterpret_cast<PFN_vkCreateDevice>(loader_sym("vkCreateDevice"));
    if (!g_next_create) return VK_ERROR_INITIALIZATION_FAILED;
    if (!ci) return g_next_create(pd, ci, a, out);
    const char* mode = std::getenv("VB_CHAIN_GUARD");
    const bool fix = !(mode && !std::strcmp(mode, "log"));
    VbChainReport r = vb_dump_pnext(stderr, "VkDeviceCreateInfo", ci);
    if (r.status == VbChainStatus::Cycle && fix && r.repeat_from) {
        auto* tail = static_cast<VkBaseOutStructure*>(const_cast<void*>(r.repeat_from));
        VkBaseOutStructure* saved = tail->pNext;
        std::fprintf(stderr, "[VulkBridge] chain guard: временно разрываю ссылку %p -> %p\n",
                     static_cast<void*>(tail), static_cast<void*>(saved));
        tail->pNext = nullptr;
        VkResult res = g_next_create(pd, ci, a, out);
        tail->pNext = saved;
        std::fprintf(stderr, "[VulkBridge] chain guard: vkCreateDevice -> %d\n", static_cast<int>(res));
        return res;
    }
    if (r.status == VbChainStatus::TooLong) return VK_ERROR_INITIALIZATION_FAILED;
    return g_next_create(pd, ci, a, out);
}

extern "C" {
VKAPI_ATTR VkResult VKAPI_CALL vkCreateDevice(VkPhysicalDevice pd, const VkDeviceCreateInfo* ci,
                                              const VkAllocationCallbacks* a, VkDevice* out) {
    return guarded_create(pd, ci, a, out);
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance inst, const char* name) {
    static auto next = reinterpret_cast<PFN_vkGetInstanceProcAddr>(loader_sym("vkGetInstanceProcAddr"));
    if (name && !std::strcmp(name, "vkCreateDevice")) return reinterpret_cast<PFN_vkVoidFunction>(&guarded_create);
    if (name && !std::strcmp(name, "vkGetInstanceProcAddr")) return reinterpret_cast<PFN_vkVoidFunction>(&vkGetInstanceProcAddr);
    return next ? next(inst, name) : nullptr;
}

// Source 2 загружает loader через dlopen + dlsym: перенаправляем нужные имена.
void* dlsym(void* handle, const char* name) {
    void* real = real_dlsym()(handle, name);
    if (!real || !name || (std::strcmp(name, "vkGetInstanceProcAddr") && std::strcmp(name, "vkCreateDevice")))
        return real;
    Dl_info info{};
    if (!dladdr(real, &info) || !info.dli_fname || !std::strstr(info.dli_fname, "libvulkan.so"))
        return real;   // символ слоя/ICD — не трогаем
    if (!std::strcmp(name, "vkCreateDevice")) return reinterpret_cast<void*>(&guarded_create);
    return reinterpret_cast<void*>(&vkGetInstanceProcAddr);
}}
