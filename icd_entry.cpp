// ─────────────────────────────────────────────────────────────────────────────
// icd_entry.cpp — экспортируемые символы Vulkan ICD и таблица функций.
//
// Loader-ICD interface версии 5:
//   vk_icdNegotiateLoaderICDInterfaceVersion
//   vk_icdGetInstanceProcAddr
//   vk_icdGetPhysicalDeviceProcAddr
//
// Поверхности: по умолчанию vkCreateXlibSurfaceKHR / vkDestroySurfaceKHR
// экспортируются из ICD (как в Mesa): loader хранит наш handle в
// VkIcdSurface::real_icd_surfaces[] и передаёт его обратно. При
// VOGL_WSI_LOADER_SURFACES=1 мы их НЕ отдаём — поверхности создаёт сам loader
// (в ICD приходит указатель на VkIcdSurfaceXlib/Xcb). Оба режима разбирает
// wsi.cpp; переключатель нужен для бисекции проблем с loader-ом.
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
    X(EnumeratePhysicalDeviceGroups) \
    X(GetPhysicalDeviceProperties2) X(GetPhysicalDeviceFeatures2) X(GetPhysicalDeviceFormatProperties2) \
    X(GetPhysicalDeviceImageFormatProperties2) X(GetPhysicalDeviceQueueFamilyProperties2) \
    X(GetPhysicalDeviceMemoryProperties2) X(GetPhysicalDeviceSparseImageFormatProperties2) \
    X(GetPhysicalDeviceExternalBufferProperties) X(GetPhysicalDeviceExternalFenceProperties) \
    X(GetPhysicalDeviceExternalSemaphoreProperties) \
    X(GetPhysicalDeviceSurfaceCapabilities2KHR) X(GetPhysicalDeviceSurfaceFormats2KHR) \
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
    X(CreateSwapchainKHR) X(DestroySwapchainKHR) X(GetSwapchainImagesKHR) X(AcquireNextImageKHR) X(QueuePresentKHR) \
    X(AcquireNextImage2KHR) \
    X(BindBufferMemory2) X(BindImageMemory2) X(GetBufferMemoryRequirements2) X(GetImageMemoryRequirements2) \
    X(GetImageSparseMemoryRequirements2) X(TrimCommandPool) X(GetDeviceQueue2) X(GetDescriptorSetLayoutSupport) \
    X(CreateSamplerYcbcrConversion) X(DestroySamplerYcbcrConversion) X(GetDeviceGroupPeerMemoryFeatures) \
    X(CmdSetDeviceMask) X(CmdDispatchBase) \
    X(CreateDescriptorUpdateTemplate) X(DestroyDescriptorUpdateTemplate) X(UpdateDescriptorSetWithTemplate)

// KHR-имена, указывающие на ту же реализацию, что и функция ядра 1.1.
#define VOGL_PHYSDEV_ALIASES(A) \
    A(GetPhysicalDeviceExternalBufferPropertiesKHR, GetPhysicalDeviceExternalBufferProperties) \
    A(GetPhysicalDeviceExternalFencePropertiesKHR, GetPhysicalDeviceExternalFenceProperties) \
    A(GetPhysicalDeviceExternalSemaphorePropertiesKHR, GetPhysicalDeviceExternalSemaphoreProperties)
#define VOGL_INSTANCE_ALIASES(A) \
    A(EnumeratePhysicalDeviceGroupsKHR, EnumeratePhysicalDeviceGroups)
#define VOGL_DEVICE_ALIASES(A) \
    A(BindBufferMemory2KHR, BindBufferMemory2) A(BindImageMemory2KHR, BindImageMemory2) \
    A(GetBufferMemoryRequirements2KHR, GetBufferMemoryRequirements2) \
    A(GetImageMemoryRequirements2KHR, GetImageMemoryRequirements2) \
    A(GetImageSparseMemoryRequirements2KHR, GetImageSparseMemoryRequirements2) \
    A(TrimCommandPoolKHR, TrimCommandPool) A(GetDescriptorSetLayoutSupportKHR, GetDescriptorSetLayoutSupport) \
    A(CreateSamplerYcbcrConversionKHR, CreateSamplerYcbcrConversion) \
    A(DestroySamplerYcbcrConversionKHR, DestroySamplerYcbcrConversion) \
    A(GetDeviceGroupPeerMemoryFeaturesKHR, GetDeviceGroupPeerMemoryFeatures) \
    A(CmdSetDeviceMaskKHR, CmdSetDeviceMask) A(CmdDispatchBaseKHR, CmdDispatchBase) \
    A(CreateDescriptorUpdateTemplateKHR, CreateDescriptorUpdateTemplate) \
    A(DestroyDescriptorUpdateTemplateKHR, DestroyDescriptorUpdateTemplate) \
    A(UpdateDescriptorSetWithTemplateKHR, UpdateDescriptorSetWithTemplate)

// Функции physical-device уровня (первый параметр — VkPhysicalDevice).
// Только их vk_icdGetPhysicalDeviceProcAddr имеет право отдавать loader-у.
#define VOGL_PHYSDEV_FUNCTIONS(X) \
    X(EnumerateDeviceExtensionProperties) X(EnumerateDeviceLayerProperties) \
    X(GetPhysicalDeviceProperties) X(GetPhysicalDeviceFeatures) X(GetPhysicalDeviceQueueFamilyProperties) \
    X(GetPhysicalDeviceMemoryProperties) X(GetPhysicalDeviceFormatProperties) \
    X(GetPhysicalDeviceImageFormatProperties) X(GetPhysicalDeviceSparseImageFormatProperties) \
    X(GetPhysicalDeviceProperties2KHR) X(GetPhysicalDeviceFeatures2KHR) X(GetPhysicalDeviceFormatProperties2KHR) \
    X(GetPhysicalDeviceImageFormatProperties2KHR) X(GetPhysicalDeviceQueueFamilyProperties2KHR) \
    X(GetPhysicalDeviceMemoryProperties2KHR) X(GetPhysicalDeviceSparseImageFormatProperties2KHR) \
    X(GetPhysicalDeviceSurfaceSupportKHR) X(GetPhysicalDeviceSurfaceCapabilitiesKHR) \
    X(GetPhysicalDeviceSurfaceFormatsKHR) X(GetPhysicalDeviceSurfacePresentModesKHR) \
    X(GetPhysicalDeviceXlibPresentationSupportKHR) X(CreateDevice) \
    X(GetPhysicalDeviceProperties2) X(GetPhysicalDeviceFeatures2) X(GetPhysicalDeviceFormatProperties2) \
    X(GetPhysicalDeviceImageFormatProperties2) X(GetPhysicalDeviceQueueFamilyProperties2) \
    X(GetPhysicalDeviceMemoryProperties2) X(GetPhysicalDeviceSparseImageFormatProperties2) \
    X(GetPhysicalDeviceExternalBufferProperties) X(GetPhysicalDeviceExternalFenceProperties) \
    X(GetPhysicalDeviceExternalSemaphoreProperties) \
    X(GetPhysicalDeviceSurfaceCapabilities2KHR) X(GetPhysicalDeviceSurfaceFormats2KHR)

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
#define ALIAS(a, t) r.emplace("vk" #a, reinterpret_cast<PFN_vkVoidFunction>(&vogl_##t));
        VOGL_INSTANCE_ALIASES(ALIAS)
        VOGL_PHYSDEV_ALIASES(ALIAS)
#undef ALIAS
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
#define ALIAS(a, t) r.emplace("vk" #a, reinterpret_cast<PFN_vkVoidFunction>(&vogl_##t));
        VOGL_DEVICE_ALIASES(ALIAS)
#undef ALIAS
        r.emplace("vkGetDeviceProcAddr", reinterpret_cast<PFN_vkVoidFunction>(&vogl_GetDeviceProcAddr));
        return r;
    }();
    return m;
}

PFN_vkVoidFunction lookup(const FnMap& m, const char* name) {
    auto it = m.find(name);
    return it == m.end() ? nullptr : it->second;
}

bool is_physdev_function(const char* n) {
    static const std::unordered_set<std::string_view> names = [] {
        std::unordered_set<std::string_view> r;
#define ADD(x) r.insert("vk" #x);
        VOGL_PHYSDEV_FUNCTIONS(ADD)
#undef ADD
#define ALIAS(a, t) r.insert("vk" #a);
        VOGL_PHYSDEV_ALIASES(ALIAS)
#undef ALIAS
        r.insert("vkGetPhysicalDeviceXcbPresentationSupportKHR");
        return r;
    }();
    return names.count(n) != 0;
}

// VOGL_WSI_LOADER_SURFACES=1: не экспортировать vkCreateXlibSurfaceKHR/vkDestroySurfaceKHR.
bool loader_owned_surfaces() {
    static const bool v = [] {
        const char* e = std::getenv("VOGL_WSI_LOADER_SURFACES");
        return e && std::atoi(e) != 0;
    }();
    return v;
}

bool is_icd_surface_function(const char* n) {
    return !std::strcmp(n, "vkCreateXlibSurfaceKHR") || !std::strcmp(n, "vkDestroySurfaceKHR");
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
        if (loader_owned_surfaces() && is_icd_surface_function(pName)) {
            vogl_log_debug("vkGetInstanceProcAddr(%s): скрыто (VOGL_WSI_LOADER_SURFACES=1)", pName);
            return nullptr;
        }
        fn = lookup(instance_map(), pName);
        if (!fn) fn = lookup(device_map(), pName);
    }
    if (!fn) vogl_log_debug("vkGetInstanceProcAddr(%s): не реализовано", pName);
    return fn;
}

// Loader вызывает её для функций physical-device уровня, которых он сам не знает
// (расширения). Отдаём ТОЛЬКО такие функции: instance/device-функции здесь
// возвращать нельзя.
extern "C" VOGL_EXPORT PFN_vkVoidFunction vk_icdGetPhysicalDeviceProcAddr(VkInstance, const char* pName) {
    if (!pName || !is_physdev_function(pName)) return nullptr;
    return lookup(instance_map(), pName);
}

// Некоторые загрузчики/инструменты ищут vkGetInstanceProcAddr напрямую.
extern "C" VOGL_EXPORT PFN_vkVoidFunction vkGetInstanceProcAddr(VkInstance instance, const char* pName) {
    return vk_icdGetInstanceProcAddr(instance, pName);
}
