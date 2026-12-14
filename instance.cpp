// ─────────────────────────────────────────────────────────────────────────────
// instance.cpp — vkCreateInstance / vkDestroyInstance
// ─────────────────────────────────────────────────────────────────────────────

#include "gl_context.hpp"
#include "vulkan11.hpp"

VkResult VKAPI_CALL vogl_CreateInstance(
    const VkInstanceCreateInfo* pCreateInfo,
    const VkAllocationCallbacks*,
    VkInstance* pInstance)
{
    vogl_log_call(__func__);
    if (!pCreateInfo || !pInstance) return VK_ERROR_INITIALIZATION_FAILED;

    const uint32_t requested = (pCreateInfo->pApplicationInfo && pCreateInfo->pApplicationInfo->apiVersion)
        ? pCreateInfo->pApplicationInfo->apiVersion : VK_API_VERSION_1_0;
    if (VK_VERSION_MAJOR(requested) != 1) {
        vogl_log_warn("Запрошена несовместимая версия Vulkan %u.%u", VK_VERSION_MAJOR(requested), VK_VERSION_MINOR(requested));
        return VK_ERROR_INCOMPATIBLE_DRIVER;
    }

    auto* inst = new (std::nothrow) VoglInstance();
    if (!inst) return VK_ERROR_OUT_OF_HOST_MEMORY;
    inst->loader_data.loaderMagic = ICD_LOADER_MAGIC;
    inst->api_version = requested;

    for (uint32_t i = 0; i < pCreateInfo->enabledExtensionCount; ++i) {
        const char* name = pCreateInfo->ppEnabledExtensionNames[i];
        if (!std::strcmp(name, VK_KHR_SURFACE_EXTENSION_NAME)) inst->ext_surface = true;
        else if (!std::strcmp(name, VK_KHR_XLIB_SURFACE_EXTENSION_NAME)) inst->ext_xlib = true;
        else if (!std::strcmp(name, "VK_KHR_xcb_surface")) inst->ext_xcb = true;
        else if (!std::strcmp(name, VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME)) inst->ext_props2 = true;
        else if (vogl_instance_extension_supported(name)) { /* get_surface_capabilities2, device_group_creation: без состояния */ }
        else {
            vogl_log_warn("Instance extension не поддерживается: %s", name);
            delete inst;
            return VK_ERROR_EXTENSION_NOT_PRESENT;
        }
    }

    inst->dpy = XOpenDisplay(nullptr);
    inst->owns_dpy = true;
    if (!inst->dpy) {
        vogl_log_warn("XOpenDisplay не удался (DISPLAY=%s)", std::getenv("DISPLAY") ? std::getenv("DISPLAY") : "<unset>");
        delete inst;
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    inst->qdpy = XOpenDisplay(nullptr);
    if (!inst->qdpy) {
        XCloseDisplay(inst->dpy);
        delete inst;
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    auto* phys = new (std::nothrow) VoglPhysicalDevice();
    if (!phys) {
        XCloseDisplay(inst->qdpy);
        XCloseDisplay(inst->dpy);
        delete inst;
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    phys->loader_data.loaderMagic = ICD_LOADER_MAGIC;
    phys->instance = inst;

    if (!vogl_gl::probe(phys)) {
        vogl_log_warn("Не удалось получить возможности OpenGL (нужен GLX и OpenGL >= 4.5)");
        delete phys;
        XCloseDisplay(inst->qdpy);
        XCloseDisplay(inst->dpy);
        delete inst;
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    if (phys->caps.gl_major < 4 || (phys->caps.gl_major == 4 && phys->caps.gl_minor < 5)) {
        vogl_log_warn("OpenGL %d.%d < 4.5: VOGL требует DSA и ARB_clip_control",
                      phys->caps.gl_major, phys->caps.gl_minor);
        delete phys;
        XCloseDisplay(inst->qdpy);
        XCloseDisplay(inst->dpy);
        delete inst;
        return VK_ERROR_INCOMPATIBLE_DRIVER;
    }

    inst->physical_devices.push_back(phys);
    *pInstance = vogl_to<VkInstance>(inst);
    vogl_log_info("Instance создан: %s | GL %d.%d | GLSL %d",
                  phys->gl_renderer.c_str(), phys->caps.gl_major, phys->caps.gl_minor,
                  phys->caps.glsl_version);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_DestroyInstance(VkInstance instance, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    if (!instance) return;
    auto* inst = vogl_from<VoglInstance>(instance);
    for (auto* p : inst->physical_devices) delete p;
    inst->physical_devices.clear();
    if (inst->qdpy) XCloseDisplay(inst->qdpy);
    if (inst->dpy && inst->owns_dpy) XCloseDisplay(inst->dpy);
    delete inst;
}
