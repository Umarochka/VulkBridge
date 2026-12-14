// ─────────────────────────────────────────────────────────────────────────────
// vogl_wsi_probe — проверка WSI СТРОГО через Vulkan Loader (без device/swapchain).
//
// Что проверяется (всё — публичные вызовы libvulkan, никаких dlopen на ICD):
//   * инстанс с VK_KHR_surface + VK_KHR_xlib_surface;
//   * vkGetPhysicalDeviceXlibPresentationSupportKHR;
//   * vkCreateXlibSurfaceKHR / vkDestroySurfaceKHR;
//   * vkGetPhysicalDeviceSurfaceSupportKHR для каждого семейства очередей;
//   * capabilities / formats / present modes и их согласованность с окном.
//
// Коды возврата: 0 — всё прошло, 1 — ошибка, 77 — пропуск (нет DISPLAY).
// Запуск: VK_DRIVER_FILES=<build>/icd_test/vogl_icd.json ./vogl_wsi_probe
// Для диагностики loader-а: VK_LOADER_DEBUG=error,warn,driver
// ─────────────────────────────────────────────────────────────────────────────

#define VK_USE_PLATFORM_XLIB_KHR
#include <vulkan/vulkan.h>
#include <X11/Xlib.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

static int g_fail = 0;
#define EXPECT(cond, ...) do { if (!(cond)) { ++g_fail; std::fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
    std::fprintf(stderr, __VA_ARGS__); std::fputc('\n', stderr); } } while (0)

int main() {
    Display* dpy = XOpenDisplay(nullptr);
    if (!dpy) { std::fprintf(stderr, "SKIP: XOpenDisplay не удался (нет DISPLAY)\n"); return 77; }
    const int screen = DefaultScreen(dpy);
    const unsigned W = 320, H = 200;
    Window win = XCreateSimpleWindow(dpy, RootWindow(dpy, screen), 50, 50, W, H, 0,
                                     BlackPixel(dpy, screen), BlackPixel(dpy, screen));
    XSelectInput(dpy, win, StructureNotifyMask);
    XMapWindow(dpy, win);
    for (;;) { XEvent e; XNextEvent(dpy, &e); if (e.type == MapNotify) break; }

    // 1. Расширения инстанса, видимые через loader.
    uint32_t extCount = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &extCount, nullptr);
    std::vector<VkExtensionProperties> exts(extCount);
    vkEnumerateInstanceExtensionProperties(nullptr, &extCount, exts.data());
    bool haveSurface = false, haveXlib = false;
    for (auto& e : exts) {
        if (!std::strcmp(e.extensionName, VK_KHR_SURFACE_EXTENSION_NAME)) haveSurface = true;
        if (!std::strcmp(e.extensionName, VK_KHR_XLIB_SURFACE_EXTENSION_NAME)) haveXlib = true;
    }
    std::printf("[WSI] instance extensions: %u (VK_KHR_surface=%d, VK_KHR_xlib_surface=%d)\n",
                extCount, haveSurface, haveXlib);
    EXPECT(haveSurface && haveXlib, "loader не отдаёт VK_KHR_surface/VK_KHR_xlib_surface");

    const char* instExt[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_XLIB_SURFACE_EXTENSION_NAME};
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "vogl_wsi_probe"; app.apiVersion = VK_API_VERSION_1_0;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app; ici.enabledExtensionCount = 2; ici.ppEnabledExtensionNames = instExt;
    VkInstance instance = VK_NULL_HANDLE;
    VkResult r = vkCreateInstance(&ici, nullptr, &instance);
    if (r != VK_SUCCESS) { std::fprintf(stderr, "FAIL vkCreateInstance -> %d\n", r); return 1; }

    uint32_t n = 1;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    r = vkEnumeratePhysicalDevices(instance, &n, &phys);
    if (r < 0 || n == 0) { std::fprintf(stderr, "FAIL vkEnumeratePhysicalDevices -> %d (n=%u)\n", r, n); return 1; }
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(phys, &props);
    std::printf("[WSI] device: %s\n", props.deviceName);

    uint32_t qn = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &qn, nullptr);
    EXPECT(qn >= 1, "нет семейств очередей");

    // 2. Presentation support (instance-level, не требует поверхности).
    const VisualID vid = XVisualIDFromVisual(DefaultVisual(dpy, screen));
    for (uint32_t q = 0; q < qn; ++q) {
        const VkBool32 ps = vkGetPhysicalDeviceXlibPresentationSupportKHR(phys, q, dpy, vid);
        std::printf("[WSI] XlibPresentationSupport(family %u) = %u\n", q, ps);
    }

    // 3. Поверхность.
    VkXlibSurfaceCreateInfoKHR sci{VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR};
    sci.dpy = dpy; sci.window = win;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    r = vkCreateXlibSurfaceKHR(instance, &sci, nullptr, &surface);
    std::printf("[WSI] vkCreateXlibSurfaceKHR -> %d\n", r);
    if (r != VK_SUCCESS) { std::fprintf(stderr, "FAIL vkCreateXlibSurfaceKHR\n"); return 1; }

    // 4. Поддержка presentation очередями — главный критерий.
    bool anySupported = false;
    for (uint32_t q = 0; q < qn; ++q) {
        VkBool32 sup = VK_FALSE;
        r = vkGetPhysicalDeviceSurfaceSupportKHR(phys, q, surface, &sup);
        std::printf("[WSI] SurfaceSupport(family %u): result=%d supported=%u\n", q, r, sup);
        EXPECT(r == VK_SUCCESS, "vkGetPhysicalDeviceSurfaceSupportKHR вернул %d", r);
        anySupported = anySupported || sup;
    }
    EXPECT(anySupported, "ни одно семейство очередей не поддерживает presentation "
                         "(если нигде в логе ICD нет строки 'SurfaceSupport:', вызов не дошёл до ICD — "
                         "см. ./vogl.sh bisect)");

    // 5. Capabilities / formats / present modes.
    VkSurfaceCapabilitiesKHR caps{};
    r = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(phys, surface, &caps);
    EXPECT(r == VK_SUCCESS, "capabilities -> %d", r);
    std::printf("[WSI] caps: images %u..%u, extent %ux%u, usage 0x%x\n", caps.minImageCount, caps.maxImageCount,
                caps.currentExtent.width, caps.currentExtent.height, caps.supportedUsageFlags);
    EXPECT(caps.currentExtent.width == W && caps.currentExtent.height == H,
           "currentExtent %ux%u != размер окна %ux%u", caps.currentExtent.width, caps.currentExtent.height, W, H);
    EXPECT(caps.minImageCount >= 1 && (caps.maxImageCount == 0 || caps.maxImageCount >= caps.minImageCount),
           "некорректные minImageCount/maxImageCount");
    EXPECT(caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, "нет COLOR_ATTACHMENT в supportedUsageFlags");

    uint32_t fn = 0;
    r = vkGetPhysicalDeviceSurfaceFormatsKHR(phys, surface, &fn, nullptr);
    EXPECT(r == VK_SUCCESS && fn > 0, "formats: result=%d count=%u", r, fn);
    std::vector<VkSurfaceFormatKHR> fmts(fn);
    r = vkGetPhysicalDeviceSurfaceFormatsKHR(phys, surface, &fn, fmts.data());
    EXPECT(r == VK_SUCCESS, "formats(2) -> %d", r);
    for (auto& f : fmts) std::printf("[WSI] format %d colorspace %d\n", static_cast<int>(f.format), static_cast<int>(f.colorSpace));

    uint32_t pn = 0;
    r = vkGetPhysicalDeviceSurfacePresentModesKHR(phys, surface, &pn, nullptr);
    EXPECT(r == VK_SUCCESS && pn > 0, "present modes: result=%d count=%u", r, pn);
    std::vector<VkPresentModeKHR> modes(pn);
    r = vkGetPhysicalDeviceSurfacePresentModesKHR(phys, surface, &pn, modes.data());
    bool fifo = false;
    for (auto m : modes) { std::printf("[WSI] present mode %d\n", static_cast<int>(m)); fifo = fifo || m == VK_PRESENT_MODE_FIFO_KHR; }
    EXPECT(fifo, "FIFO обязателен по спецификации");

    vkDestroySurfaceKHR(instance, surface, nullptr);
    vkDestroyInstance(instance, nullptr);
    XDestroyWindow(dpy, win);
    XCloseDisplay(dpy);

    if (g_fail) { std::printf("vogl_wsi_probe: FAILED (%d проверок)\n", g_fail); return 1; }
    std::printf("vogl_wsi_probe: OK\n");
    return 0;
}
