// Минимальный mock-ICD: ABI Vulkan описан вручную (без заголовков).
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int32_t VkResult;
typedef void* VkInstance; typedef void* VkPhysicalDevice;
typedef uint64_t VkSurfaceKHR; typedef uint32_t VkBool32;
typedef void (*PFN_void)(void);
#define ICD_LOADER_MAGIC 0x01CDC0DEu
#define VKAPI
typedef struct { uintptr_t magic; int dummy; } Obj;

static int g_export_surface_create = 0;   // MOCK_ICD_OWN_SURFACE=1
#define LOG(...) do { fprintf(stderr, "[MOCK-ICD] " __VA_ARGS__); fputc('\n', stderr); } while (0)

typedef struct { char name[256]; uint32_t spec; } ExtProps;

static VkResult VKAPI m_EnumInstExt(const char* layer, uint32_t* n, ExtProps* p) {
    static const char* names[] = {"VK_KHR_surface", "VK_KHR_xlib_surface"};
    static const uint32_t specs[] = {25, 6};
    if (layer) return -9; // LAYER_NOT_PRESENT
    if (!p) { *n = 2; return 0; }
    uint32_t c = *n < 2 ? *n : 2;
    for (uint32_t i = 0; i < c; i++) { memset(&p[i], 0, sizeof(ExtProps)); strcpy(p[i].name, names[i]); p[i].spec = specs[i]; }
    *n = c; return c < 2 ? 5 /*INCOMPLETE*/ : 0;
}
static VkResult VKAPI m_CreateInstance(const void* ci, const void* a, VkInstance* out) {
    Obj* o = calloc(1, sizeof *o); o->magic = ICD_LOADER_MAGIC; *out = o; LOG("vkCreateInstance"); return 0;
}
static void VKAPI m_DestroyInstance(VkInstance i, const void* a) { LOG("vkDestroyInstance"); }
static Obj g_pd = {ICD_LOADER_MAGIC, 0};
static VkResult VKAPI m_EnumPD(VkInstance i, uint32_t* n, VkPhysicalDevice* p) {
    if (!p) { *n = 1; return 0; }
    if (*n < 1) return 5; p[0] = &g_pd; *n = 1; return 0;
}
static void VKAPI m_GetPDProps(VkPhysicalDevice pd, void* props) {
    memset(props, 0, 824); uint32_t* u = props; u[0] = (1u<<22); /*1.0*/ u[4] = 1; strcpy((char*)props + 20, "mock gpu");
}
static void VKAPI m_GetQFP(VkPhysicalDevice pd, uint32_t* n, void* p) {
    if (!p) { *n = 1; return; }
    memset(p, 0, 24); ((uint32_t*)p)[0] = 7; ((uint32_t*)p)[1] = 4; *n = 1;
}
static VkResult VKAPI m_EnumDevExt(VkPhysicalDevice pd, const char* l, uint32_t* n, void* p) { if (!p) *n = 0; return 0; }
static VkResult VKAPI m_SurfSupport(VkPhysicalDevice pd, uint32_t qf, VkSurfaceKHR s, VkBool32* sup) {
    LOG("vkGetPhysicalDeviceSurfaceSupportKHR(pd=%p qf=%u surface=0x%llx)", pd, qf, (unsigned long long)s);
    *sup = 1; return 0;
}
static VkResult VKAPI m_CreateXlibSurface(VkInstance i, const void* ci, const void* a, VkSurfaceKHR* out) {
    Obj* o = calloc(1, 64); o->magic = 0xABCD; *out = (VkSurfaceKHR)(uintptr_t)o; LOG("vkCreateXlibSurfaceKHR (ICD-owned) -> %p", (void*)o); return 0;
}
static void VKAPI m_DestroySurface(VkInstance i, VkSurfaceKHR s, const void* a) { LOG("vkDestroySurfaceKHR"); }


static void VKAPI m_GetFeatures(VkPhysicalDevice pd, void* p) { memset(p, 0, 220); }
static void VKAPI m_GetFmtProps(VkPhysicalDevice pd, int f, void* p) { memset(p, 0, 12); }
static VkResult VKAPI m_GetImgFmtProps(VkPhysicalDevice pd, int f, int t, int ti, uint32_t u, uint32_t fl, void* p) { return -11; }
static void VKAPI m_GetMemProps(VkPhysicalDevice pd, void* p) { memset(p, 0, 520); }
static void VKAPI m_GetSparse(VkPhysicalDevice pd, int f, int t, int s, int ti, uint32_t* n, void* p) { *n = 0; }
static VkResult VKAPI m_CreateDevice(VkPhysicalDevice pd, const void* ci, const void* a, void** d) { return -1; }
static PFN_void VKAPI m_GetDevPA(void* d, const char* n) { return NULL; }

typedef struct { const char* n; PFN_void f; int surfaceCreate; } Ent;
static VkResult VKAPI m_EnumInstVer(uint32_t* v);
static const Ent ents[] = {
    {"vkEnumerateInstanceVersion", (PFN_void)m_EnumInstVer, 0},
    {"vkGetPhysicalDeviceFeatures", (PFN_void)m_GetFeatures, 0},
    {"vkGetPhysicalDeviceFormatProperties", (PFN_void)m_GetFmtProps, 0},
    {"vkGetPhysicalDeviceImageFormatProperties", (PFN_void)m_GetImgFmtProps, 0},
    {"vkGetPhysicalDeviceMemoryProperties", (PFN_void)m_GetMemProps, 0},
    {"vkGetPhysicalDeviceSparseImageFormatProperties", (PFN_void)m_GetSparse, 0},
    {"vkCreateDevice", (PFN_void)m_CreateDevice, 0},
    {"vkGetDeviceProcAddr", (PFN_void)m_GetDevPA, 0},
    {"vkCreateInstance", (PFN_void)m_CreateInstance, 0},
    {"vkEnumerateInstanceExtensionProperties", (PFN_void)m_EnumInstExt, 0},
    {"vkDestroyInstance", (PFN_void)m_DestroyInstance, 0},
    {"vkEnumeratePhysicalDevices", (PFN_void)m_EnumPD, 0},
    {"vkGetPhysicalDeviceProperties", (PFN_void)m_GetPDProps, 0},
    {"vkGetPhysicalDeviceQueueFamilyProperties", (PFN_void)m_GetQFP, 0},
    {"vkEnumerateDeviceExtensionProperties", (PFN_void)m_EnumDevExt, 0},
    {"vkGetPhysicalDeviceSurfaceSupportKHR", (PFN_void)m_SurfSupport, 0},
    {"vkCreateXlibSurfaceKHR", (PFN_void)m_CreateXlibSurface, 1},
    {"vkDestroySurfaceKHR", (PFN_void)m_DestroySurface, 1},
};
__attribute__((visibility("default"))) VkResult vk_icdNegotiateLoaderICDInterfaceVersion(uint32_t* v) { if (*v > 5) *v = 5; LOG("negotiate -> %u", *v); return 0; }
__attribute__((visibility("default"))) PFN_void vk_icdGetInstanceProcAddr(VkInstance i, const char* name) {
    g_export_surface_create = getenv("MOCK_ICD_OWN_SURFACE") != NULL;
    for (unsigned k = 0; k < sizeof ents / sizeof *ents; k++)
        if (!strcmp(ents[k].n, name)) {
            if (ents[k].surfaceCreate && !g_export_surface_create) return NULL;
            if (!i && strcmp(name, "vkCreateInstance") && strcmp(name, "vkEnumerateInstanceExtensionProperties") && (!getenv("MOCK_VOGL_QUIRKS") || strcmp(name, "vkEnumerateInstanceVersion"))) return NULL;
            return ents[k].f;
        }
    return NULL;
}

static VkResult VKAPI m_EnumInstVer(uint32_t* v) { *v = (1u<<22); return 0; }
__attribute__((visibility("default"))) PFN_void vk_icdGetPhysicalDeviceProcAddr(VkInstance i, const char* name) {
    if (!getenv("MOCK_VOGL_QUIRKS")) return NULL;
    for (unsigned k = 0; k < sizeof ents / sizeof *ents; k++) if (!strcmp(ents[k].n, name)) return ents[k].f;
    return NULL;
}
