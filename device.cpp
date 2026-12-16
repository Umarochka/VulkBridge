// ─────────────────────────────────────────────────────────────────────────────
// device.cpp — vkCreateDevice / vkDestroyDevice / vkGetDeviceQueue
// ─────────────────────────────────────────────────────────────────────────────

#include "gl_context.hpp"
#include "vulkan11.hpp"
#include "vb_pnext.hpp"
#include <vulkan/vk_layer.h>

VkResult VKAPI_CALL vogl_CreateDevice(
    VkPhysicalDevice physicalDevice,
    const VkDeviceCreateInfo* pCreateInfo,
    const VkAllocationCallbacks*,
    VkDevice* pDevice)
{
    vogl_log_call(__func__);
    if (!physicalDevice || !pCreateInfo || !pDevice) return VK_ERROR_INITIALIZATION_FAILED;
    auto* phys = vogl_from<VoglPhysicalDevice>(physicalDevice);

    auto* dev = new (std::nothrow) VoglDevice();
    if (!dev) return VK_ERROR_OUT_OF_HOST_MEMORY;
    dev->physical = phys;
    dev->loader_data.loaderMagic = ICD_LOADER_MAGIC;

    // Расширения устройства
    for (uint32_t i = 0; i < pCreateInfo->enabledExtensionCount; ++i) {
        const char* name = pCreateInfo->ppEnabledExtensionNames[i];
        if (!std::strcmp(name, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) {
            dev->ext_swapchain = true;
        } else if (vogl_device_extension_supported(name)) {
            // maintenance1/2/3, dedicated_allocation, *_memory_requirements2, bind_memory2, ...
        } else {
            vogl_log_warn("Device extension не поддерживается: %s", name);
            delete dev;
            return VK_ERROR_EXTENSION_NOT_PRESENT;
        }
    }

    // Фичи: из pEnabledFeatures или из VkPhysicalDeviceFeatures2KHR в pNext.
    const VkPhysicalDeviceFeatures* requested = pCreateInfo->pEnabledFeatures;
    for (auto [node, node_guard] = vb_pnext_begin<const VkBaseInStructure>(pCreateInfo->pNext); node_guard.admit(node, __func__); node = node->pNext)
    {
        if (node->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2_KHR) {
            requested = &reinterpret_cast<const VkPhysicalDeviceFeatures2KHR*>(node)->features;
        } else if (vogl_is_core11_feature_struct(node->sType)) {
            const char* what = "";
            if (!vogl_core11_features_supported(node, &what)) {
                vogl_log_warn("Запрошена неподдерживаемая feature: %s", what);
                delete dev;
                return VK_ERROR_FEATURE_NOT_PRESENT;
            }
        } else if (node->sType == VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO) {
            // служебная структура loader — нормальна
        } else {
            vogl_log_debug("CreateDevice: игнорирую pNext sType=%d", static_cast<int>(node->sType));
        }
    }
    if (requested) {
        const auto* req = reinterpret_cast<const VkBool32*>(requested);
        const auto* sup = reinterpret_cast<const VkBool32*>(&phys->features);
        constexpr size_t n = sizeof(VkPhysicalDeviceFeatures) / sizeof(VkBool32);
        static const char* const names[n] = {
            "robustBufferAccess", "fullDrawIndexUint32", "imageCubeArray", "independentBlend",
            "geometryShader", "tessellationShader", "sampleRateShading", "dualSrcBlend", "logicOp",
            "multiDrawIndirect", "drawIndirectFirstInstance", "depthClamp", "depthBiasClamp",
            "fillModeNonSolid", "depthBounds", "wideLines", "largePoints", "alphaToOne",
            "multiViewport", "samplerAnisotropy", "textureCompressionETC2",
            "textureCompressionASTC_LDR", "textureCompressionBC", "occlusionQueryPrecise",
            "pipelineStatisticsQuery", "vertexPipelineStoresAndAtomics", "fragmentStoresAndAtomics",
            "shaderTessellationAndGeometryPointSize", "shaderImageGatherExtended",
            "shaderStorageImageExtendedFormats", "shaderStorageImageMultisample",
            "shaderStorageImageReadWithoutFormat", "shaderStorageImageWriteWithoutFormat",
            "shaderUniformBufferArrayDynamicIndexing", "shaderSampledImageArrayDynamicIndexing",
            "shaderStorageBufferArrayDynamicIndexing", "shaderStorageImageArrayDynamicIndexing",
            "shaderClipDistance", "shaderCullDistance", "shaderFloat64", "shaderInt64",
            "shaderInt16", "shaderResourceResidency", "shaderResourceMinLod", "sparseBinding",
            "sparseResidencyBuffer", "sparseResidencyImage2D", "sparseResidencyImage3D",
            "sparseResidency2Samples", "sparseResidency4Samples", "sparseResidency8Samples",
            "sparseResidency16Samples", "sparseResidencyAliased", "variableMultisampleRate",
            "inheritedQueries"};
        for (size_t i = 0; i < n; ++i) {
            if (req[i] && !sup[i]) {
                vogl_log_warn("Запрошена неподдерживаемая feature: %s", names[i]);
                delete dev;
                return VK_ERROR_FEATURE_NOT_PRESENT;
            }
        }
        dev->enabled_features = *requested;
    }

    // Очереди
    uint32_t total = 0;
    for (uint32_t i = 0; i < pCreateInfo->queueCreateInfoCount; ++i) {
        const auto& q = pCreateInfo->pQueueCreateInfos[i];
        if (q.queueFamilyIndex != 0 || q.queueCount == 0) {
            delete dev;
            return VK_ERROR_INITIALIZATION_FAILED;
        }
        total += q.queueCount;
    }
    if (total > phys->queue_family.queueCount) {
        delete dev;
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    VkResult r = vogl_gl::init_device(dev);
    if (r != VK_SUCCESS) {
        vogl_gl::destroy_device(dev);
        delete dev;
        return r;
    }

    for (uint32_t i = 0; i < total; ++i) {
        auto* q = new VoglQueue();
        q->loader_data.loaderMagic = ICD_LOADER_MAGIC;
        q->device = dev;
        q->family = 0;
        q->index = i;
        dev->queues.push_back(q);
    }

    *pDevice = vogl_to<VkDevice>(dev);
    vogl_log_info("Device создан (%u queue)", total);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_DestroyDevice(VkDevice device, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    if (!device) return;
    auto* dev = vogl_from<VoglDevice>(device);
    vogl_gl::destroy_device(dev);
    for (auto* q : dev->queues) delete q;
    dev->queues.clear();
    delete dev;
}

void VKAPI_CALL vogl_GetDeviceQueue(VkDevice device, uint32_t family, uint32_t index, VkQueue* pQueue) {
    vogl_log_call(__func__);
    if (!device || !pQueue) return;
    auto* dev = vogl_from<VoglDevice>(device);
    *pQueue = VK_NULL_HANDLE;
    if (family != 0) return;
    if (index < dev->queues.size()) *pQueue = vogl_to<VkQueue>(dev->queues[index]);
}
