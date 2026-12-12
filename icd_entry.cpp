// ─────────────────────────────────────────────────────────────────────────────
// icd_entry.cpp — экспортируемые символы Vulkan ICD и таблица функций.
//
// Loader-ICD interface версии 5:
//   vk_icdNegotiateLoaderICDInterfaceVersion
//   vk_icdGetInstanceProcAddr
//   vk_icdGetPhysicalDeviceProcAddr
//
// vkCreate*SurfaceKHR / vkDestroySurfaceKHR мы НЕ экспортируем: поверхности
// создаёт сам loader (VkIcdSurface*), см. wsi.cpp.
//
// Каждая функция объявляется через VOGL_DECL (тип берётся из PFN_vk*), поэтому
// несовпадение сигнатуры с Vulkan обнаруживается компилятором/линкером.
// ─────────────────────────────────────────────────────────────────────────────

#include "vogl_common.hpp"
#include <cstdio>

// ── Все реализованные функции ──────────────────────────────────────────────
#define VOGL_INSTANCE_FUNCTIONS(X) \
    X(CreateInstance) X(DestroyInstance) X(EnumeratePhysicalDevices) \
    X(EnumerateInstanceExtensionProperties) X(EnumerateInstanceLayerProperties) X(EnumerateInstanceVersion) \
    X(EnumerateDeviceExtensionProperties) X(EnumerateDeviceLayerProperties) \
    X(GetPhysicalDeviceProperties) X(GetPhysicalDeviceFeatures) X(GetPhysicalDeviceQueueFamilyProperties) \
    X(GetPhysicalDeviceMemoryProperties) X(GetPhysicalDeviceFormatProperties) \
    X(GetPhysicalDeviceImageFormatProperties) X(GetPhysicalDeviceSparseImageFormatProperties) \
    X(GetPhysicalDeviceProperties2KHR) X(GetPhysicalDeviceFeatures2KHR) X(GetPhysicalDeviceFormatProperties2KHR) \
    X(GetPhysicalDeviceImageFormatProperties2KHR) X(GetPhysicalDeviceQueueFamilyProperties2KHR) \
    X(GetPhysicalDeviceMemoryProperties2KHR) X(GetPhysicalDeviceSparseImageFormatProperties2KHR) \
    X(CreateXlibSurfaceKHR) X(DestroySurfaceKHR) \
    X(GetPhysicalDeviceSurfaceSupportKHR) X(GetPhysicalDeviceSurfaceCapabilitiesKHR) \
    X(GetPhysicalDeviceSurfaceFormatsKHR) X(GetPhysicalDeviceSurfacePresentModesKHR) \
    X(GetPhysicalDeviceXlibPresentationSupportKHR) \
    X(CreateDevice) X(GetDeviceProcAddr)

#define VOGL_DEVICE_FUNCTIONS(X) \
    X(DestroyDevice) X(GetDeviceQueue) X(QueueSubmit) X(QueueWaitIdle) X(DeviceWaitIdle) X(QueueBindSparse) \
    X(AllocateMemory) X(FreeMemory) X(MapMemory) X(UnmapMemory) X(FlushMappedMemoryRanges) \
    X(InvalidateMappedMemoryRanges) X(GetDeviceMemoryCommitment) \
    X(CreateBuffer) X(DestroyBuffer) X(GetBufferMemoryRequirements) X(BindBufferMemory) \
    X(CreateBufferView) X(DestroyBufferView) \
    X(CreateImage) X(DestroyImage) X(GetImageMemoryRequirements) X(BindImageMemory) \
    X(GetImageSubresourceLayout) X(GetImageSparseMemoryRequirements) \
    X(CreateImageView) X(DestroyImageView) X(CreateSampler) X(DestroySampler) \
    X(CreateShaderModule) X(DestroyShaderModule) \
    X(CreateDescriptorSetLayout) X(DestroyDescriptorSetLayout) X(CreatePipelineLayout) X(DestroyPipelineLayout) \
    X(CreateDescriptorPool) X(DestroyDescriptorPool) X(ResetDescriptorPool) X(AllocateDescriptorSets) \
    X(FreeDescriptorSets) X(UpdateDescriptorSets) \
    X(CreatePipelineCache) X(DestroyPipelineCache) X(GetPipelineCacheData) X(MergePipelineCaches) \
    X(CreateGraphicsPipelines) X(CreateComputePipelines) X(DestroyPipeline) \
    X(CreateRenderPass) X(DestroyRenderPass) X(GetRenderAreaGranularity) \
    X(CreateFramebuffer) X(DestroyFramebuffer) \
    X(CreateCommandPool) X(DestroyCommandPool) X(ResetCommandPool) X(AllocateCommandBuffers) \
    X(FreeCommandBuffers) X(ResetCommandBuffer) X(BeginCommandBuffer) X(EndCommandBuffer) \
    X(CmdBeginRenderPass) X(CmdNextSubpass) X(CmdEndRenderPass) X(CmdBindPipeline) X(CmdBindDescriptorSets) \
    X(CmdBindVertexBuffers) X(CmdBindIndexBuffer) X(CmdDraw) X(CmdDrawIndexed) X(CmdDrawIndirect) \
    X(CmdDrawIndexedIndirect) X(CmdDispatch) X(CmdDispatchIndirect) \
    X(CmdSetViewport) X(CmdSetScissor) X(CmdSetLineWidth) X(CmdSetDepthBias) X(CmdSetBlendConstants) \
    X(CmdSetDepthBounds) X(CmdSetStencilCompareMask) X(CmdSetStencilWriteMask) X(CmdSetStencilReference) \
    X(CmdPushConstants) X(CmdCopyBuffer) X(CmdCopyImage) X(CmdBlitImage) X(CmdCopyBufferToImage) \
    X(CmdCopyImageToBuffer) X(CmdUpdateBuffer) X(CmdFillBuffer) X(CmdClearColorImage) \
    X(CmdClearDepthStencilImage) X(CmdClearAttachments) X(CmdResolveImage) X(CmdPipelineBarrier) \
    X(CmdSetEvent) X(CmdResetEvent) X(CmdWaitEvents) X(CmdExecuteCommands) X(CmdBeginQuery) X(CmdEndQuery) \
    X(CmdResetQueryPool) X(CmdWriteTimestamp) X(CmdCopyQueryPoolResults) \
    X(CreateFence) X(DestroyFence) X(ResetFences) X(GetFenceStatus) X(WaitForFences) \
    X(CreateSemaphore) X(DestroySemaphore) X(CreateEvent) X(DestroyEvent) X(GetEventStatus) X(SetEvent) X(ResetEvent) \
    X(CreateQueryPool) X(DestroyQueryPool) X(GetQueryPoolResults) \
    X(CreateSwapchainKHR) X(DestroySwapchainKHR) X(GetSwapchainImagesKHR) X(AcquireNextImageKHR) X(QueuePresentKHR)

#define VOGL_DECLARE(n) VOGL_DECL(n);
VOGL_INSTANCE_FUNCTIONS(VOGL_DECLARE)
VOGL_DEVICE_FUNCTIONS(VOGL_DECLARE)
#undef VOGL_DECLARE

// xcb: сигнатуру задаём вручную (xcb_connection_t* → void*), чтобы не зависеть
// от xcb-заголовков; ABI идентичен.
VkBool32 VKAPI_CALL vogl_GetPhysicalDeviceXcbPresentationSupportKHR(VkPhysicalDevice, uint32_t, void*, uint32_t);

namespace {

using FnMap = std::unordered_map<std::string_view, PFN_vkVoidFunction>;

const FnMap& instance_map() {
    static const FnMap m = [] {
        FnMap r;
#define ADD(n) r.emplace("vk" #n, reinterpret_cast<PFN_vkVoidFunction>(&vogl_##n));
        VOGL_INSTANCE_FUNCTIONS(ADD)
#undef ADD
        r.emplace("vkGetPhysicalDeviceXcbPresentationSupportKHR",
                  reinterpret_cast<PFN_vkVoidFunction>(&vogl_GetPhysicalDeviceXcbPresentationSupportKHR));
        return r;
    }();
    return m;
}

const FnMap& device_map() {
    static const FnMap m = [] {
        FnMap r;
#define ADD(n) r.emplace("vk" #n, reinterpret_cast<PFN_vkVoidFunction>(&vogl_##n));
        VOGL_DEVICE_FUNCTIONS(ADD)
#undef ADD
        r.emplace("vkGetDeviceProcAddr", reinterpret_cast<PFN_vkVoidFunction>(&vogl_GetDeviceProcAddr));
        return r;
    }();
    return m;
}

PFN_vkVoidFunction lookup(const FnMap& m, const char* name) {
    auto it = m.find(name);
    return it == m.end() ? nullptr : it->second;
}

bool is_global_function(const char* n) {
    return !std::strcmp(n, "vkCreateInstance") ||
           !std::strcmp(n, "vkEnumerateInstanceExtensionProperties") ||
           !std::strcmp(n, "vkEnumerateInstanceLayerProperties") ||
           !std::strcmp(n, "vkEnumerateInstanceVersion");
}

} // namespace

PFN_vkVoidFunction VKAPI_CALL vogl_GetDeviceProcAddr(VkDevice, const char* pName) {
    if (!pName) return nullptr;
    PFN_vkVoidFunction fn = lookup(device_map(), pName);
    if (!fn) vogl_log_debug("vkGetDeviceProcAddr(%s): не реализовано", pName);
    return fn;
}

// ─────────────────────────────────────────────────────────────────────────────
// Экспорт для loader
// ─────────────────────────────────────────────────────────────────────────────

extern "C" VOGL_EXPORT VkResult vk_icdNegotiateLoaderICDInterfaceVersion(uint32_t* pVersion) {
    if (!pVersion) return VK_ERROR_INITIALIZATION_FAILED;
    constexpr uint32_t kVersion = 5;
    if (*pVersion > kVersion) *pVersion = kVersion;
    vogl_log_info("ICD interface version negotiated: %u", *pVersion);
    return VK_SUCCESS;
}

extern "C" VOGL_EXPORT PFN_vkVoidFunction vk_icdGetInstanceProcAddr(VkInstance instance, const char* pName) {
    if (!pName) return nullptr;
    PFN_vkVoidFunction fn = nullptr;
    if (!instance) {
        fn = is_global_function(pName) ? lookup(instance_map(), pName) : nullptr;
    } else {
        fn = lookup(instance_map(), pName);
        if (!fn) fn = lookup(device_map(), pName);
    }
    if (std::strcmp(pName, "vkGetPhysicalDeviceSurfaceSupportKHR") == 0) {
        std::fprintf(stderr, "[VOGL DISPATCH] GetInstanceProcAddr instance=%p name=%s result=%p\\n",
                     reinterpret_cast<void*>(instance), pName,
                     reinterpret_cast<void*>(fn));
    }
    if (!fn) vogl_log_debug("vkGetInstanceProcAddr(%s): не реализовано", pName);
    return fn;
}

extern "C" VOGL_EXPORT PFN_vkVoidFunction vk_icdGetPhysicalDeviceProcAddr(VkInstance instance, const char* pName) {
    if (!pName) return nullptr;
    PFN_vkVoidFunction fn = lookup(instance_map(), pName);
    std::fprintf(stderr,
        "[VOGL PHYS-PROC] instance=%p name=%s result=%p\\n",
        reinterpret_cast<void*>(instance), pName,
        reinterpret_cast<void*>(fn));
    return fn;
}

// Некоторые загрузчики/инструменты ищут vkGetInstanceProcAddr напрямую.
extern "C" VOGL_EXPORT PFN_vkVoidFunction vkGetInstanceProcAddr(VkInstance instance, const char* pName) {
    return vk_icdGetInstanceProcAddr(instance, pName);
}
