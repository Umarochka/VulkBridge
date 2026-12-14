#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <dlfcn.h>
typedef int32_t VkResult; typedef void* VkInstance; typedef void* VkPD; typedef uint64_t VkSurf; typedef uint32_t VkBool32;
typedef void (*PFN)(void);
typedef struct { uint32_t sType; const void* pNext; const char* an; uint32_t av; const char* en; uint32_t ev; uint32_t api; } AppInfo;
typedef struct { uint32_t sType; const void* pNext; uint32_t flags; const AppInfo* app; uint32_t lc; const char* const* ln; uint32_t ec; const char* const* en; } InstCI;
typedef struct { uint32_t sType; const void* pNext; uint32_t flags; void* dpy; unsigned long window; } XlibCI;
int main(void) {
    void* h = dlopen("libvulkan.so.1", RTLD_NOW);
    PFN (*gipa)(VkInstance, const char*) = dlsym(h, "vkGetInstanceProcAddr");
    VkResult (*create)(const InstCI*, const void*, VkInstance*) = (void*)gipa(NULL, "vkCreateInstance");
    const char* ext[] = {"VK_KHR_surface", "VK_KHR_xlib_surface"};
    AppInfo ai = {0}; ai.api = 1u << 22;
    InstCI ci = {1, 0, 0, &ai, 0, 0, 2, ext};
    VkInstance inst; VkResult r = create(&ci, NULL, &inst); printf("vkCreateInstance=%d\n", r); if (r) return 1;
    VkResult (*enumpd)(VkInstance, uint32_t*, VkPD*) = (void*)gipa(inst, "vkEnumeratePhysicalDevices");
    uint32_t n = 1; VkPD pd; r = enumpd(inst, &n, &pd); printf("enumPD=%d n=%u\n", r, n);
    VkResult (*mk)(VkInstance, const XlibCI*, const void*, VkSurf*) = (void*)gipa(inst, "vkCreateXlibSurfaceKHR");
    XlibCI xc = {1000004000u, 0, 0, (void*)0x1000, 42}; VkSurf s = 0;
    r = mk(inst, &xc, NULL, &s); printf("vkCreateXlibSurfaceKHR=%d surface=0x%llx\n", r, (unsigned long long)s);
    VkResult (*sup)(VkPD, uint32_t, VkSurf, VkBool32*) = (void*)gipa(inst, "vkGetPhysicalDeviceSurfaceSupportKHR");
    VkBool32 b = 0; r = sup(pd, 0, s, &b); printf("SurfaceSupport via loader: result=%d supported=%u\n", r, b);
    return 0;
}
