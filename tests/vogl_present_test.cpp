// ─────────────────────────────────────────────────────────────────────────────
// vogl_present_test — проверка WSI: окно X11, VK_KHR_xlib_surface, swapchain,
// рендер цветного треугольника и показ ~3 секунды.
//
// Что должно быть видно: окно 640x480 с плавно меняющимся фоном и
// треугольником ВЕРШИНОЙ ВВЕРХ: нижние углы красный (слева) и зелёный (справа),
// верхняя вершина — синяя. Если треугольник перевёрнут — ошибка в Y-flip.
// Запуск: VK_DRIVER_FILES=<build>/icd_test/vogl_icd.json ./vogl_present_test
// ─────────────────────────────────────────────────────────────────────────────

#define VK_USE_PLATFORM_XLIB_KHR
#include <vulkan/vulkan.h>
#include <X11/Xlib.h>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <vector>
#include <unistd.h>
#include <dlfcn.h>

#include "tri.vert.spv.h"
#include "tri.frag.spv.h"

#define CHECK(expr) do { VkResult r_ = (expr); if (r_ < 0) { \
    std::fprintf(stderr, "FAIL %s:%d: %s -> %d\n", __FILE__, __LINE__, #expr, static_cast<int>(r_)); \
    return 1; } } while (0)

static uint32_t find_memory(const VkPhysicalDeviceMemoryProperties& mp, uint32_t bits, VkMemoryPropertyFlags want) {
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want) return i;
    return 0;
}

int main() {
    constexpr uint32_t WIDTH = 640, HEIGHT = 480;

    Display* dpy = XOpenDisplay(nullptr);
    if (!dpy) { std::fprintf(stderr, "XOpenDisplay failed\n"); return 2; }
    const int screen = DefaultScreen(dpy);
    Window win = XCreateSimpleWindow(dpy, RootWindow(dpy, screen), 100, 100, WIDTH, HEIGHT, 0,
                                     BlackPixel(dpy, screen), BlackPixel(dpy, screen));
    XStoreName(dpy, win, "VOGL present test");
    XSelectInput(dpy, win, StructureNotifyMask);
    XMapWindow(dpy, win);
    for (;;) { XEvent e; XNextEvent(dpy, &e); if (e.type == MapNotify) break; }

    const char* inst_ext[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_XLIB_SURFACE_EXTENSION_NAME};
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "vogl_present_test"; app.apiVersion = VK_API_VERSION_1_0;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app; ici.enabledExtensionCount = 2; ici.ppEnabledExtensionNames = inst_ext;
    VkInstance instance;
    CHECK(vkCreateInstance(&ici, nullptr, &instance));

    uint32_t n = 1;
    VkPhysicalDevice phys;
    CHECK(vkEnumeratePhysicalDevices(instance, &n, &phys));
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(phys, &mp);

    VkXlibSurfaceCreateInfoKHR sci{VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR};
    sci.dpy = dpy; sci.window = win;
    VkSurfaceKHR surface;
    CHECK(vkCreateXlibSurfaceKHR(instance, &sci, nullptr, &surface));

    // Прямой вызов ICD в обход Vulkan Loader.
    const char* icd_path = std::getenv("VOGL_ICD_LIBRARY");
    if (!icd_path) {
        std::fprintf(stderr, "[DIRECT ICD] VOGL_ICD_LIBRARY is not set\n");
        return 4;
    }

    void* icd_handle = dlopen(icd_path, RTLD_NOW | RTLD_LOCAL);
    if (!icd_handle) {
        std::fprintf(stderr, "[DIRECT ICD] dlopen failed: %s\n", dlerror());
        return 4;
    }

    auto icd_gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
        dlsym(icd_handle, "vk_icdGetInstanceProcAddr"));

    std::printf("[DIRECT ICD] library=%s\n", icd_path);
    std::printf("[DIRECT ICD] GIPA=%p\n",
                reinterpret_cast<void*>(icd_gipa));

    if (!icd_gipa) {
        std::fprintf(stderr, "[DIRECT ICD] GIPA symbol not found: %s\n", dlerror());
        return 4;
    }

    VkInstance marker = reinterpret_cast<VkInstance>(
        static_cast<uintptr_t>(1));

    auto direct_icd_fn =
        reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceSupportKHR>(
            icd_gipa(marker, "vkGetPhysicalDeviceSurfaceSupportKHR"));

    std::printf("[DIRECT ICD] SurfaceSupport function=%p\n",
                reinterpret_cast<void*>(direct_icd_fn));

    VkBool32 icd_supported = VK_FALSE;
    if (direct_icd_fn) {
        VkResult icd_result =
            direct_icd_fn(phys, 0, surface, &icd_supported);

        std::printf("[DIRECT ICD] result=%d supported=%u\n",
                    static_cast<int>(icd_result), icd_supported);
    }

    dlclose(icd_handle);
    uint32_t qcount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &qcount, nullptr);
    std::printf("[DIAG] queue family count=%u\n", qcount);

    VkQueueFamilyProperties qprops{};
    uint32_t qcapacity = 1;
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &qcapacity, &qprops);
    std::printf("[DIAG] queue[0] flags=0x%x count=%u\n",
                qprops.queueFlags, qprops.queueCount);

    auto surface_support_fn =
        reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceSupportKHR>(
            vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceSurfaceSupportKHR"));

    std::printf("[DIAG] function pointer=%p\n",
                reinterpret_cast<void*>(surface_support_fn));

    Dl_info loader_info{};
    if (surface_support_fn &&
        dladdr(reinterpret_cast<void*>(surface_support_fn), &loader_info)) {
        std::printf("[DIAG] pointer module=%s\n",
                    loader_info.dli_fname ? loader_info.dli_fname : "(null)");
        std::printf("[DIAG] pointer symbol=%s\n",
                    loader_info.dli_sname ? loader_info.dli_sname : "(unknown)");
        std::printf("[DIAG] symbol address=%p\n", loader_info.dli_saddr);
    } else {
        std::printf("[DIAG] dladdr failed\n");
    }

    VkBool32 direct_supported = VK_FALSE;
    if (surface_support_fn) {
        VkResult direct_result =
            surface_support_fn(phys, 0, surface, &direct_supported);
        std::printf("[DIAG] direct result=%d supported=%u\n",
                    static_cast<int>(direct_result), direct_supported);
    }

    VkBool32 supported = VK_FALSE;
    VkResult normal_result =
        vkGetPhysicalDeviceSurfaceSupportKHR(phys, 0, surface, &supported);
    std::printf("[DIAG] normal result=%d supported=%u\n",
                static_cast<int>(normal_result), supported);
    if (!supported) { std::fprintf(stderr, "очередь не поддерживает presentation\n"); return 3; }

    float prio = 1.0f;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueCount = 1; qi.pQueuePriorities = &prio;
    const char* dev_ext[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    di.queueCreateInfoCount = 1; di.pQueueCreateInfos = &qi;
    di.enabledExtensionCount = 1; di.ppEnabledExtensionNames = dev_ext;
    VkDevice device;
    CHECK(vkCreateDevice(phys, &di, nullptr, &device));
    VkQueue queue;
    vkGetDeviceQueue(device, 0, 0, &queue);

    VkSurfaceCapabilitiesKHR caps;
    CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(phys, surface, &caps));
    std::printf("Surface: %ux%u, images %u..%u\n", caps.currentExtent.width, caps.currentExtent.height,
                caps.minImageCount, caps.maxImageCount);
    const VkFormat format = VK_FORMAT_B8G8R8A8_UNORM;

    VkSwapchainCreateInfoKHR sc{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    sc.surface = surface; sc.minImageCount = 3; sc.imageFormat = format;
    sc.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR; sc.imageExtent = caps.currentExtent;
    sc.imageArrayLayers = 1; sc.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    sc.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE; sc.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    sc.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR; sc.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    sc.clipped = VK_TRUE;
    VkSwapchainKHR swapchain;
    CHECK(vkCreateSwapchainKHR(device, &sc, nullptr, &swapchain));
    uint32_t count = 0;
    CHECK(vkGetSwapchainImagesKHR(device, swapchain, &count, nullptr));
    std::vector<VkImage> images(count);
    CHECK(vkGetSwapchainImagesKHR(device, swapchain, &count, images.data()));

    // Render pass + framebuffers.
    VkAttachmentDescription a{};
    a.format = format; a.samples = VK_SAMPLE_COUNT_1_BIT;
    a.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    a.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED; a.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sp{};
    sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS; sp.colorAttachmentCount = 1; sp.pColorAttachments = &ref;
    VkRenderPassCreateInfo rpi{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rpi.attachmentCount = 1; rpi.pAttachments = &a; rpi.subpassCount = 1; rpi.pSubpasses = &sp;
    VkRenderPass rp;
    CHECK(vkCreateRenderPass(device, &rpi, nullptr, &rp));

    std::vector<VkImageView> views(count);
    std::vector<VkFramebuffer> fbs(count);
    for (uint32_t i = 0; i < count; ++i) {
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = images[i]; vi.viewType = VK_IMAGE_VIEW_TYPE_2D; vi.format = format;
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        CHECK(vkCreateImageView(device, &vi, nullptr, &views[i]));
        VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fi.renderPass = rp; fi.attachmentCount = 1; fi.pAttachments = &views[i];
        fi.width = caps.currentExtent.width; fi.height = caps.currentExtent.height; fi.layers = 1;
        CHECK(vkCreateFramebuffer(device, &fi, nullptr, &fbs[i]));
    }

    // Вершины: нижние — красная (слева) и зелёная (справа), верхняя — синяя.
    const float verts[] = {-0.6f, 0.6f, 1, 0, 0,   0.6f, 0.6f, 0, 1, 0,   0.0f, -0.6f, 0, 0, 1};
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = sizeof(verts); bci.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    VkBuffer vb;
    CHECK(vkCreateBuffer(device, &bci, nullptr, &vb));
    VkMemoryRequirements mr;
    vkGetBufferMemoryRequirements(device, vb, &mr);
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = mr.size;
    mai.memoryTypeIndex = find_memory(mp, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkDeviceMemory vm;
    CHECK(vkAllocateMemory(device, &mai, nullptr, &vm));
    CHECK(vkBindBufferMemory(device, vb, vm, 0));
    void* map;
    CHECK(vkMapMemory(device, vm, 0, VK_WHOLE_SIZE, 0, &map));
    std::memcpy(map, verts, sizeof(verts));

    VkShaderModule vs, fs;
    VkShaderModuleCreateInfo smi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    smi.codeSize = sizeof(spv_tri_vert); smi.pCode = spv_tri_vert;
    CHECK(vkCreateShaderModule(device, &smi, nullptr, &vs));
    smi.codeSize = sizeof(spv_tri_frag); smi.pCode = spv_tri_frag;
    CHECK(vkCreateShaderModule(device, &smi, nullptr, &fs));

    VkPushConstantRange pcr{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 16};
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.pushConstantRangeCount = 1; pli.pPushConstantRanges = &pcr;
    VkPipelineLayout layout;
    CHECK(vkCreatePipelineLayout(device, &pli, nullptr, &layout));

    VkPipelineShaderStageCreateInfo st[2]{};
    st[0].sType = st[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT; st[0].module = vs; st[0].pName = "main";
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; st[1].module = fs; st[1].pName = "main";
    VkVertexInputBindingDescription bind{0, 20, VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription attrs[2] = {{0, 0, VK_FORMAT_R32G32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 8}};
    VkPipelineVertexInputStateCreateInfo vin{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vin.vertexBindingDescriptionCount = 1; vin.pVertexBindingDescriptions = &bind;
    vin.vertexAttributeDescriptionCount = 2; vin.pVertexAttributeDescriptions = attrs;
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkViewport vp{0, 0, static_cast<float>(caps.currentExtent.width), static_cast<float>(caps.currentExtent.height), 0, 1};
    VkRect2D scissor{{0, 0}, caps.currentExtent};
    VkPipelineViewportStateCreateInfo vps{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vps.viewportCount = 1; vps.pViewports = &vp; vps.scissorCount = 1; vps.pScissors = &scissor;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL; rs.cullMode = VK_CULL_MODE_BACK_BIT;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState ba{}; ba.colorWriteMask = 0xF;
    VkPipelineColorBlendStateCreateInfo cbs{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cbs.attachmentCount = 1; cbs.pAttachments = &ba;
    VkGraphicsPipelineCreateInfo gpi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gpi.stageCount = 2; gpi.pStages = st; gpi.pVertexInputState = &vin; gpi.pInputAssemblyState = &ia;
    gpi.pViewportState = &vps; gpi.pRasterizationState = &rs; gpi.pMultisampleState = &ms;
    gpi.pColorBlendState = &cbs; gpi.layout = layout; gpi.renderPass = rp;
    VkPipeline pipe;
    CHECK(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &gpi, nullptr, &pipe));

    VkCommandPoolCreateInfo cpi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cpi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandPool pool;
    CHECK(vkCreateCommandPool(device, &cpi, nullptr, &pool));
    VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.commandPool = pool; cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; cai.commandBufferCount = 1;
    VkCommandBuffer cb;
    CHECK(vkAllocateCommandBuffers(device, &cai, &cb));

    VkSemaphoreCreateInfo semi{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VkSemaphore image_ready, render_done;
    CHECK(vkCreateSemaphore(device, &semi, nullptr, &image_ready));
    CHECK(vkCreateSemaphore(device, &semi, nullptr, &render_done));
    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    VkFence fence;
    CHECK(vkCreateFence(device, &fci, nullptr, &fence));

    const int kFrames = 180;
    int presented = 0;
    for (int frame = 0; frame < kFrames; ++frame) {
        CHECK(vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX));
        CHECK(vkResetFences(device, 1, &fence));
        uint32_t index = 0;
        VkResult r = vkAcquireNextImageKHR(device, swapchain, UINT64_MAX, image_ready, VK_NULL_HANDLE, &index);
        if (r < 0) { std::fprintf(stderr, "acquire: %d\n", static_cast<int>(r)); return 1; }

        CHECK(vkResetCommandBuffer(cb, 0));
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        CHECK(vkBeginCommandBuffer(cb, &bi));
        const float t = static_cast<float>(frame) / 60.0f;
        VkClearValue clear{};
        clear.color = {{0.15f + 0.1f * std::sin(t), 0.15f + 0.1f * std::sin(t + 2.0f), 0.2f, 1.0f}};
        VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rbi.renderPass = rp; rbi.framebuffer = fbs[index]; rbi.renderArea = {{0, 0}, caps.currentExtent};
        rbi.clearValueCount = 1; rbi.pClearValues = &clear;
        vkCmdBeginRenderPass(cb, &rbi, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
        const float tint[4] = {1, 1, 1, 1};
        vkCmdPushConstants(cb, layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 16, tint);
        VkDeviceSize off = 0;
        vkCmdBindVertexBuffers(cb, 0, 1, &vb, &off);
        vkCmdDraw(cb, 3, 1, 0, 0);
        vkCmdEndRenderPass(cb);
        CHECK(vkEndCommandBuffer(cb));

        VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.waitSemaphoreCount = 1; si.pWaitSemaphores = &image_ready; si.pWaitDstStageMask = &wait_stage;
        si.commandBufferCount = 1; si.pCommandBuffers = &cb;
        si.signalSemaphoreCount = 1; si.pSignalSemaphores = &render_done;
        CHECK(vkQueueSubmit(queue, 1, &si, fence));

        VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        pi.waitSemaphoreCount = 1; pi.pWaitSemaphores = &render_done;
        pi.swapchainCount = 1; pi.pSwapchains = &swapchain; pi.pImageIndices = &index;
        r = vkQueuePresentKHR(queue, &pi);
        if (r < 0) { std::fprintf(stderr, "present: %d\n", static_cast<int>(r)); return 1; }
        ++presented;
    }
    vkDeviceWaitIdle(device);
    std::printf("Показано кадров: %d из %d\n", presented, kFrames);
    return presented == kFrames ? 0 : 1;
}
