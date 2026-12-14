#include <cstdio>
// ─────────────────────────────────────────────────────────────────────────────
// wsi.cpp — VK_KHR_surface / VK_KHR_xlib_surface / VK_KHR_xcb_surface /
//           VK_KHR_swapchain поверх GLX.
//
// Поверхности создаёт Vulkan Loader (мы не экспортируем vkCreate*SurfaceKHR):
// в ICD приходит VkSurfaceKHR == указатель на VkIcdSurfaceXlib / ...Xcb.
//
// Swapchain-изображения — обычные GL-текстуры (VkImage). vkQueuePresentKHR:
//   1. fence + flush в основном контексте;
//   2. переключение на контекст presentation (shared с основным) для окна;
//   3. glBlitFramebuffer с переворотом по Y в back buffer окна;
//   4. glXSwapBuffers; возврат в основной контекст.
// ─────────────────────────────────────────────────────────────────────────────

#include "gl_context.hpp"
#include "formats.hpp"

namespace {

// Поверхность, созданная самим ICD (vkCreateXlibSurfaceKHR экспортируется из ICD).
// Loader хранит её handle в VkIcdSurface::real_icd_surfaces[] и при вызовах
// surface-функций передаёт именно его. Подлинность проверяем по реестру
// инстанса (VoglInstance::surfaces), а НЕ разыменованием произвольного указателя.
struct VoglSurfaceXlib {
    VoglInstance* owner = nullptr;
    Display* display = nullptr;  // borrowed: Display принадлежит приложению
    Window window = 0;
};

// Зеркало VkIcdSurfaceXcb (xcb-заголовки не подключаем; ABI идентичен).
struct VoglIcdSurfaceXcb {
    VkIcdSurfaceBase base;
    void* connection;
    uint32_t window;
};

// Определяет окно по handle поверхности. Три варианта владельца:
//   1. поверхность создал наш ICD (реестр инстанса);
//   2. поверхность создал loader: VkIcdSurfaceXlib (platform == XLIB);
//   3. поверхность создал loader: VkIcdSurfaceXcb  (platform == XCB).
// kind (необязательный) получает человекочитаемое описание для логов.
bool surface_window(VoglInstance* inst, VkSurfaceKHR surface, Window* win, const char** kind = nullptr) {
    if (!inst || !surface || !win) return false;
    const void* p = reinterpret_cast<const void*>(surface);

    {
        std::lock_guard<std::mutex> lk(inst->surf_mutex);
        if (inst->surfaces.count(p)) {
            const auto* own = static_cast<const VoglSurfaceXlib*>(p);
            if (own->owner != inst || !own->window) return false;
            *win = own->window;
            if (kind) *kind = "ICD-owned xlib";
            return true;
        }
    }

    // Не наш handle: это структура loader-а (VkIcdSurface*), начинающаяся с VkIcdSurfaceBase.
    if (reinterpret_cast<uintptr_t>(p) % alignof(VkIcdSurfaceBase) != 0) return false;
    const auto* base = static_cast<const VkIcdSurfaceBase*>(p);
    switch (base->platform) {
    case VK_ICD_WSI_PLATFORM_XLIB: {
        const auto* x = static_cast<const VkIcdSurfaceXlib*>(p);
        *win = static_cast<Window>(x->window);
        if (kind) *kind = "loader-owned xlib";
        return *win != 0;
    }
    case VK_ICD_WSI_PLATFORM_XCB: {
        const auto* x = static_cast<const VoglIcdSurfaceXcb*>(p);
        *win = static_cast<Window>(x->window);
        if (kind) *kind = "loader-owned xcb";
        return *win != 0;
    }
    default:
        return false;
    }
}

bool window_size(VoglInstance* inst, Window w, uint32_t* ww, uint32_t* wh) {
    std::lock_guard<std::mutex> lk(inst->q_mutex);
    vogl_gl::XErrorTrap trap(inst->qdpy);
    Window root = 0;
    int x = 0, y = 0;
    unsigned int width = 0, height = 0, border = 0, depth = 0;
    const int st = XGetGeometry(inst->qdpy, w, &root, &x, &y, &width, &height, &border, &depth);
    if (trap.failed() || !st) return false;
    *ww = width;
    *wh = height;
    return true;
}

bool is_supported_swapchain_format(VkFormat f) {
    return f == VK_FORMAT_B8G8R8A8_UNORM || f == VK_FORMAT_B8G8R8A8_SRGB ||
           f == VK_FORMAT_R8G8B8A8_UNORM || f == VK_FORMAT_R8G8B8A8_SRGB;
}

typedef void (*PFNSwapIntervalEXT)(Display*, GLXDrawable, int);

} // namespace

// ═════════════════════════════════════════════════════════════════════════════
// ICD-owned Xlib surface
// ═════════════════════════════════════════════════════════════════════════════

VkResult VKAPI_CALL vogl_CreateXlibSurfaceKHR(
    VkInstance instance,
    const VkXlibSurfaceCreateInfoKHR* pInfo,
    const VkAllocationCallbacks*,
    VkSurfaceKHR* pSurface)
{
    vogl_log_call(__func__);
    if (!instance || !pInfo || !pSurface)
        return VK_ERROR_INITIALIZATION_FAILED;

    *pSurface = VK_NULL_HANDLE;
    auto* inst = vogl_from<VoglInstance>(instance);

    if (!inst->ext_surface || !inst->ext_xlib)
        return VK_ERROR_EXTENSION_NOT_PRESENT;

    if (pInfo->sType != VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR ||
        !pInfo->dpy || !pInfo->window)
        return VK_ERROR_INITIALIZATION_FAILED;

    uint32_t width = 0, height = 0;
    if (!window_size(inst, pInfo->window, &width, &height))
        return VK_ERROR_SURFACE_LOST_KHR;

    auto* surface = new (std::nothrow) VoglSurfaceXlib();
    if (!surface) return VK_ERROR_OUT_OF_HOST_MEMORY;

    surface->owner = inst;
    surface->display = pInfo->dpy;
    surface->window = pInfo->window;
    {
        std::lock_guard<std::mutex> lk(inst->surf_mutex);
        inst->surfaces.insert(static_cast<const void*>(surface));
    }

    *pSurface = vogl_to<VkSurfaceKHR>(surface);
    vogl_log_info("Xlib surface создана (ICD-owned): handle=%p window=0x%lx extent=%ux%u",
                  static_cast<void*>(surface), static_cast<unsigned long>(surface->window), width, height);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_DestroySurfaceKHR(
    VkInstance instance,
    VkSurfaceKHR surfaceHandle,
    const VkAllocationCallbacks*)
{
    vogl_log_call(__func__);
    if (!instance || !surfaceHandle) return;

    auto* inst = vogl_from<VoglInstance>(instance);
    auto* surface = reinterpret_cast<VoglSurfaceXlib*>(surfaceHandle);
    {
        std::lock_guard<std::mutex> lk(inst->surf_mutex);
        if (inst->surfaces.erase(static_cast<const void*>(surface)) == 0) {
            vogl_log_warn("DestroySurfaceKHR: handle %p не создавался этим ICD — игнорируется",
                          reinterpret_cast<void*>(surfaceHandle));
            return;
        }
    }
    delete surface;
}

// ═════════════════════════════════════════════════════════════════════════════
// Surface queries
// ═════════════════════════════════════════════════════════════════════════════

VkResult VKAPI_CALL vogl_GetPhysicalDeviceSurfaceSupportKHR(
    VkPhysicalDevice pd, uint32_t queueFamily, VkSurfaceKHR surface,
    VkBool32* pSupported)
{
    vogl_log_call(__func__);
    if (!pd || !pSupported) return VK_ERROR_INITIALIZATION_FAILED;

    *pSupported = VK_FALSE;
    auto* phys = vogl_from<VoglPhysicalDevice>(pd);
    Window win = 0;
    const char* kind = "?";

    if (!surface_window(phys->instance, surface, &win, &kind)) {
        vogl_log_warn("SurfaceSupport: handle %p не опознан как поверхность (ни ICD-owned, ни loader-owned xlib/xcb)",
                      reinterpret_cast<void*>(surface));
        return VK_ERROR_SURFACE_LOST_KHR;
    }

    if (queueFamily != 0) {
        vogl_log_info("SurfaceSupport: family=%u не существует (есть только 0) -> supported=0", queueFamily);
        return VK_SUCCESS;
    }

    uint32_t width = 0, height = 0;
    if (!window_size(phys->instance, win, &width, &height)) {
        vogl_log_warn("SurfaceSupport: окно 0x%lx недоступно (XGetGeometry)", static_cast<unsigned long>(win));
        return VK_ERROR_SURFACE_LOST_KHR;
    }

    *pSupported = VK_TRUE;
    vogl_log_info("SurfaceSupport: family=%u window=0x%lx (%s, %ux%u) supported=1",
                  queueFamily, static_cast<unsigned long>(win), kind, width, height);
    return VK_SUCCESS;
}

VkResult VKAPI_CALL vogl_GetPhysicalDeviceSurfaceCapabilitiesKHR(
    VkPhysicalDevice pd, VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR* p)
{
    vogl_log_call(__func__);
    if (!pd || !p) return VK_ERROR_INITIALIZATION_FAILED;
    auto* phys = vogl_from<VoglPhysicalDevice>(pd);
    Window win = 0;
    uint32_t w = 0, h = 0;
    if (!surface_window(phys->instance, surface, &win) || !window_size(phys->instance, win, &w, &h))
        return VK_ERROR_SURFACE_LOST_KHR;
    *p = {};
    p->minImageCount = 2;
    p->maxImageCount = 8;
    p->currentExtent = {w, h};
    p->minImageExtent = {1, 1};
    const uint32_t maxdim = static_cast<uint32_t>(phys->caps.max_texture_size);
    p->maxImageExtent = {maxdim, maxdim};
    p->maxImageArrayLayers = 1;
    p->supportedTransforms = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    p->currentTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    p->supportedCompositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR | VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    p->supportedUsageFlags = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                             VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    return VK_SUCCESS;
}

VkResult VKAPI_CALL vogl_GetPhysicalDeviceSurfaceFormatsKHR(
    VkPhysicalDevice, VkSurfaceKHR, uint32_t* pCount, VkSurfaceFormatKHR* p)
{
    vogl_log_call(__func__);
    static const VkSurfaceFormatKHR formats[] = {
        {VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR},
        {VK_FORMAT_B8G8R8A8_SRGB,  VK_COLOR_SPACE_SRGB_NONLINEAR_KHR},
        {VK_FORMAT_R8G8B8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR},
        {VK_FORMAT_R8G8B8A8_SRGB,  VK_COLOR_SPACE_SRGB_NONLINEAR_KHR},
    };
    constexpr uint32_t n = sizeof(formats) / sizeof(formats[0]);
    if (!pCount) return VK_ERROR_INITIALIZATION_FAILED;
    if (!p) { *pCount = n; return VK_SUCCESS; }
    const uint32_t copy = std::min(*pCount, n);
    for (uint32_t i = 0; i < copy; ++i) p[i] = formats[i];
    *pCount = copy;
    return copy < n ? VK_INCOMPLETE : VK_SUCCESS;
}

VkResult VKAPI_CALL vogl_GetPhysicalDeviceSurfacePresentModesKHR(
    VkPhysicalDevice, VkSurfaceKHR, uint32_t* pCount, VkPresentModeKHR* p)
{
    vogl_log_call(__func__);
    static const VkPresentModeKHR modes[] = {
        VK_PRESENT_MODE_FIFO_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_MAILBOX_KHR};
    constexpr uint32_t n = 3;
    if (!pCount) return VK_ERROR_INITIALIZATION_FAILED;
    if (!p) { *pCount = n; return VK_SUCCESS; }
    const uint32_t copy = std::min(*pCount, n);
    for (uint32_t i = 0; i < copy; ++i) p[i] = modes[i];
    *pCount = copy;
    return copy < n ? VK_INCOMPLETE : VK_SUCCESS;
}

VkBool32 VKAPI_CALL vogl_GetPhysicalDeviceXlibPresentationSupportKHR(
    VkPhysicalDevice, uint32_t queueFamily, Display*, VisualID)
{
    vogl_log_call(__func__);
    return queueFamily == 0 ? VK_TRUE : VK_FALSE;
}

// Сигнатура xcb: (VkPhysicalDevice, uint32_t, xcb_connection_t*, xcb_visualid_t)
VkBool32 VKAPI_CALL vogl_GetPhysicalDeviceXcbPresentationSupportKHR(
    VkPhysicalDevice, uint32_t queueFamily, void*, uint32_t)
{
    vogl_log_call(__func__);
    return queueFamily == 0 ? VK_TRUE : VK_FALSE;
}

// ═════════════════════════════════════════════════════════════════════════════
// Swapchain
// ═════════════════════════════════════════════════════════════════════════════

static GLXFBConfig find_window_fbconfig(Display* dpy, Window win) {
    XWindowAttributes attrs;
    {
        vogl_gl::XErrorTrap trap(dpy);
        if (!XGetWindowAttributes(dpy, win, &attrs) || trap.failed()) return nullptr;
    }
    const VisualID vid = XVisualIDFromVisual(attrs.visual);
    const int screen = XScreenNumberOfScreen(attrs.screen);
    int n = 0;
    GLXFBConfig* cfgs = glXGetFBConfigs(dpy, screen, &n);
    if (!cfgs) return nullptr;
    GLXFBConfig best = nullptr;
    for (int i = 0; i < n; ++i) {
        int v = 0, dt = 0, rt = 0, db = 0;
        glXGetFBConfigAttrib(dpy, cfgs[i], GLX_VISUAL_ID, &v);
        glXGetFBConfigAttrib(dpy, cfgs[i], GLX_DRAWABLE_TYPE, &dt);
        glXGetFBConfigAttrib(dpy, cfgs[i], GLX_RENDER_TYPE, &rt);
        glXGetFBConfigAttrib(dpy, cfgs[i], GLX_DOUBLEBUFFER, &db);
        if (static_cast<VisualID>(v) != vid || !(dt & GLX_WINDOW_BIT) || !(rt & GLX_RGBA_BIT)) continue;
        if (!best || db) best = cfgs[i];
        if (db) break;
    }
    XFree(cfgs);
    return best;
}

VkResult VKAPI_CALL vogl_CreateSwapchainKHR(
    VkDevice device, const VkSwapchainCreateInfoKHR* pInfo,
    const VkAllocationCallbacks*, VkSwapchainKHR* pSwapchain)
{
    vogl_log_call(__func__);
    if (!device || !pInfo || !pSwapchain) return VK_ERROR_INITIALIZATION_FAILED;
    auto* dev = vogl_from<VoglDevice>(device);
    VoglInstance* inst = dev->physical->instance;

    if (!is_supported_swapchain_format(pInfo->imageFormat)) {
        vogl_log_warn("CreateSwapchain: формат %d не поддерживается", static_cast<int>(pInfo->imageFormat));
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    Window win = 0;
    if (!surface_window(inst, pInfo->surface, &win)) return VK_ERROR_SURFACE_LOST_KHR;
    const VoglFormatInfo* fi = vogl_format_info(pInfo->imageFormat);

    VoglGLScope scope(dev);
    if (!scope.ok()) return VK_ERROR_DEVICE_LOST;

    auto* sc = new (std::nothrow) VoglSwapchain();
    if (!sc) return VK_ERROR_OUT_OF_HOST_MEMORY;
    sc->dev = dev;
    sc->dpy = inst->dpy;
    sc->window = win;
    sc->extent = pInfo->imageExtent;
    sc->format = pInfo->imageFormat;
    sc->present_mode = pInfo->presentMode;

    // Presentation: переиспользуем ресурсы старого swapchain, если он есть.
    auto* old = vogl_from<VoglSwapchain>(pInfo->oldSwapchain);
    if (old && old->window == win && old->pctx) {
        sc->fbc = old->fbc; sc->gwin = old->gwin; sc->pctx = old->pctx; sc->read_fbo = old->read_fbo;
        sc->swap_interval = -1;
        old->fbc = nullptr; old->gwin = 0; old->pctx = nullptr; old->read_fbo = 0;
        old->retired = true;
    } else {
        sc->fbc = find_window_fbconfig(inst->dpy, win);
        if (!sc->fbc) {
            vogl_log_warn("CreateSwapchain: нет GLX FBConfig для визуала окна 0x%lx", static_cast<unsigned long>(win));
            delete sc;
            return VK_ERROR_NATIVE_WINDOW_IN_USE_KHR;
        }
        {
            vogl_gl::XErrorTrap trap(inst->dpy);
            sc->gwin = glXCreateWindow(inst->dpy, sc->fbc, win, nullptr);
            if (trap.failed()) sc->gwin = 0;
        }
        if (!sc->gwin) {
            vogl_log_warn("glXCreateWindow не удался");
            delete sc;
            return VK_ERROR_NATIVE_WINDOW_IN_USE_KHR;
        }
        sc->pctx = vogl_gl::create_context(inst->dpy, sc->fbc, dev->ctx);
        if (!sc->pctx) {
            vogl_log_warn("Не удалось создать presentation-контекст");
            glXDestroyWindow(inst->dpy, sc->gwin);
            delete sc;
            return VK_ERROR_INITIALIZATION_FAILED;
        }
    }

    // Изображения swapchain.
    const uint32_t count = std::max(pInfo->minImageCount, 2u);
    for (uint32_t i = 0; i < count; ++i) {
        auto* im = new VoglImage();
        im->dev = dev;
        im->type = VK_IMAGE_TYPE_2D;
        im->format = pInfo->imageFormat;
        im->extent = {pInfo->imageExtent.width, pInfo->imageExtent.height, 1};
        im->usage = pInfo->imageUsage;
        im->fi = fi;
        im->target = GL_TEXTURE_2D;
        im->is_swapchain = true;
        im->owns_tex = false;
        glCreateTextures(GL_TEXTURE_2D, 1, &im->tex);
        glTextureStorage2D(im->tex, 1, fi->internal, static_cast<GLsizei>(im->extent.width),
                           static_cast<GLsizei>(im->extent.height));
        GLuint view = 0;
        glGenTextures(1, &view);
        glTextureView(view, GL_TEXTURE_2D, im->tex, GL_RGBA8, 0, 1, 0, 1);
        sc->images.push_back(im);
        sc->present_views.push_back(view);
    }
    vogl_gl_check("CreateSwapchainKHR");
    vogl_log_info("Swapchain: %ux%u, %u изображений, формат %d, режим %d",
                  sc->extent.width, sc->extent.height, count,
                  static_cast<int>(sc->format), static_cast<int>(sc->present_mode));
    *pSwapchain = vogl_to<VkSwapchainKHR>(sc);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_DestroySwapchainKHR(VkDevice device, VkSwapchainKHR swapchain, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    if (!device || !swapchain) return;
    auto* dev = vogl_from<VoglDevice>(device);
    auto* sc = vogl_from<VoglSwapchain>(swapchain);
    Display* dpy = dev->physical->instance->dpy;
    {
        VoglGLScope scope(dev);
        if (scope.ok()) {
            for (auto* im : sc->images) {
                if (im->tex) glDeleteTextures(1, &im->tex);
                delete im;
            }
            for (GLuint v : sc->present_views) if (v) glDeleteTextures(1, &v);
            if (sc->pctx) {
                if (sc->read_fbo && glXMakeContextCurrent(dpy, sc->gwin, sc->gwin, sc->pctx)) {
                    glDeleteFramebuffers(1, &sc->read_fbo);
                    vogl_gl_rebind_main(dev);
                }
                glXDestroyContext(dpy, sc->pctx);
            }
            if (sc->gwin) glXDestroyWindow(dpy, sc->gwin);
        }
    }
    delete sc;
}

VkResult VKAPI_CALL vogl_GetSwapchainImagesKHR(
    VkDevice, VkSwapchainKHR swapchain, uint32_t* pCount, VkImage* pImages)
{
    vogl_log_call(__func__);
    if (!swapchain || !pCount) return VK_ERROR_INITIALIZATION_FAILED;
    auto* sc = vogl_from<VoglSwapchain>(swapchain);
    const uint32_t n = static_cast<uint32_t>(sc->images.size());
    if (!pImages) { *pCount = n; return VK_SUCCESS; }
    const uint32_t copy = std::min(*pCount, n);
    for (uint32_t i = 0; i < copy; ++i) pImages[i] = vogl_to<VkImage>(sc->images[i]);
    *pCount = copy;
    return copy < n ? VK_INCOMPLETE : VK_SUCCESS;
}

VkResult VKAPI_CALL vogl_AcquireNextImageKHR(
    VkDevice device, VkSwapchainKHR swapchain, uint64_t, VkSemaphore semaphore, VkFence fence,
    uint32_t* pImageIndex)
{
    vogl_log_call(__func__);
    if (!device || !swapchain || !pImageIndex) return VK_ERROR_INITIALIZATION_FAILED;
    auto* dev = vogl_from<VoglDevice>(device);
    auto* sc = vogl_from<VoglSwapchain>(swapchain);
    if (sc->retired) return VK_ERROR_OUT_OF_DATE_KHR;

    uint32_t w = 0, h = 0;
    if (!window_size(dev->physical->instance, sc->window, &w, &h)) return VK_ERROR_SURFACE_LOST_KHR;
    if (w != sc->extent.width || h != sc->extent.height) return VK_ERROR_OUT_OF_DATE_KHR;

    *pImageIndex = sc->next_image;
    sc->next_image = (sc->next_image + 1) % static_cast<uint32_t>(sc->images.size());
    if (semaphore) vogl_from<VoglSemaphore>(semaphore)->signaled.store(true);
    if (fence) {
        auto* f = vogl_from<VoglFence>(fence);
        std::lock_guard<std::mutex> lk(f->m);
        f->signaled = true;
        f->submitted = false;
    }
    return VK_SUCCESS;
}

// Показ одного изображения. Вызывается под GL scope основного контекста.
static VkResult present_one(VoglDevice* dev, VoglSwapchain* sc, uint32_t index) {
    VoglInstance* inst = dev->physical->instance;
    Display* dpy = inst->dpy;
    if (sc->retired || index >= sc->images.size() || !sc->pctx) return VK_ERROR_OUT_OF_DATE_KHR;

    uint32_t ww = 0, wh = 0;
    if (!window_size(inst, sc->window, &ww, &wh)) return VK_ERROR_SURFACE_LOST_KHR;
    if (ww == 0 || wh == 0) return VK_SUCCESS;   // окно свёрнуто

    // Команды основного контекста должны быть видны presentation-контексту.
    GLsync sync = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush();

    bool switched;
    {
        vogl_gl::XErrorTrap trap(dpy);
        switched = glXMakeContextCurrent(dpy, sc->gwin, sc->gwin, sc->pctx) != 0 && !trap.failed();
    }
    if (!switched) {
        glDeleteSync(sync);
        vogl_gl_rebind_main(dev);
        return VK_ERROR_SURFACE_LOST_KHR;
    }

    if (!sc->read_fbo) {
        vogl_gl::install_debug_callback();
        glCreateFramebuffers(1, &sc->read_fbo);
        glNamedFramebufferReadBuffer(sc->read_fbo, GL_COLOR_ATTACHMENT0);
    }
    glWaitSync(sync, 0, GL_TIMEOUT_IGNORED);
    glDeleteSync(sync);

    glNamedFramebufferTexture(sc->read_fbo, GL_COLOR_ATTACHMENT0, sc->present_views[index], 0);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glDrawBuffer(GL_BACK);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    const bool same = ww == sc->extent.width && wh == sc->extent.height;
    // Строка 0 изображения — верх картинки в Vulkan, но низ в GL: переворачиваем по Y.
    glBlitNamedFramebuffer(sc->read_fbo, 0,
                           0, 0, static_cast<GLint>(sc->extent.width), static_cast<GLint>(sc->extent.height),
                           0, static_cast<GLint>(wh), static_cast<GLint>(ww), 0,
                           GL_COLOR_BUFFER_BIT, same ? GL_NEAREST : GL_LINEAR);

    const int interval = sc->present_mode == VK_PRESENT_MODE_FIFO_KHR ? 1 : 0;
    if (sc->swap_interval != interval) {
        auto fn = reinterpret_cast<PFNSwapIntervalEXT>(
            glXGetProcAddressARB(reinterpret_cast<const GLubyte*>("glXSwapIntervalEXT")));
        if (fn) fn(dpy, sc->gwin, interval);
        sc->swap_interval = interval;
    }
    glXSwapBuffers(dpy, sc->gwin);
    vogl_gl_check("present");

    vogl_gl_rebind_main(dev);
    return same ? VK_SUCCESS : VK_SUBOPTIMAL_KHR;
}

VkResult VKAPI_CALL vogl_QueuePresentKHR(VkQueue queue, const VkPresentInfoKHR* pInfo) {
    vogl_log_call(__func__);
    if (!queue || !pInfo) return VK_ERROR_INITIALIZATION_FAILED;
    VoglDevice* dev = vogl_from<VoglQueue>(queue)->device;
    VoglGLScope scope(dev);
    if (!scope.ok()) return VK_ERROR_DEVICE_LOST;

    for (uint32_t i = 0; i < pInfo->waitSemaphoreCount; ++i)
        vogl_from<VoglSemaphore>(pInfo->pWaitSemaphores[i])->signaled.store(false);

    VkResult overall = VK_SUCCESS;
    for (uint32_t i = 0; i < pInfo->swapchainCount; ++i) {
        auto* sc = vogl_from<VoglSwapchain>(pInfo->pSwapchains[i]);
        const VkResult r = present_one(dev, sc, pInfo->pImageIndices[i]);
        if (pInfo->pResults) pInfo->pResults[i] = r;
        if (r != VK_SUCCESS && (overall == VK_SUCCESS || r < 0)) overall = r;
    }
    return overall;
}
