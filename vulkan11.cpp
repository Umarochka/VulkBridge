// ─────────────────────────────────────────────────────────────────────────────
// vulkan11.cpp — ядро Vulkan 1.1 и родственные KHR-расширения:
//   * VK_KHR_get_physical_device_properties2 / Vulkan 1.1 *2-функции с учётом pNext-цепочек;
//   * VK_KHR_get_memory_requirements2, bind_memory2, dedicated_allocation, maintenance1/2/3;
//   * VK_KHR_descriptor_update_template, VK_KHR_device_group(_creation) (одно устройство);
//   * VK_KHR_get_surface_capabilities2, vkAcquireNextImage2KHR.
//
// Принципы: pNext-структуры, которых мы не знаем, пропускаются (по спецификации);
// известные заполняются ЧЕСТНЫМИ значениями — фичи, которых нет, возвращаются false.
// ─────────────────────────────────────────────────────────────────────────────

#include "gl_context.hpp"
#include "formats.hpp"
#include "vulkan11.hpp"
#include "vb_pnext.hpp"
#include <type_traits>
#include <algorithm>
#include <cstddef>
#include <cstdio>

// Функции, реализованные в других файлах.
VOGL_DECL(BindBufferMemory);
VOGL_DECL(BindImageMemory);
VOGL_DECL(GetBufferMemoryRequirements);
VOGL_DECL(GetImageMemoryRequirements);
VOGL_DECL(GetDeviceQueue);
VOGL_DECL(UpdateDescriptorSets);
VOGL_DECL(CmdDispatch);
VOGL_DECL(GetPhysicalDeviceFormatProperties);
VOGL_DECL(GetPhysicalDeviceImageFormatProperties);
VOGL_DECL(GetPhysicalDeviceSurfaceCapabilitiesKHR);
VOGL_DECL(GetPhysicalDeviceSurfaceFormatsKHR);
VOGL_DECL(AcquireNextImageKHR);

namespace {

VoglPhysicalDevice* phys_of(VkPhysicalDevice d) { return vogl_from<VoglPhysicalDevice>(d); }

// ── Таблицы расширений ──────────────────────────────────────────────────
VkExtensionProperties ext(const char* name, uint32_t spec) {
    VkExtensionProperties e{};
    std::snprintf(e.extensionName, sizeof(e.extensionName), "%s", name);
    e.specVersion = spec;
    return e;
}

bool contains(const std::vector<VkExtensionProperties>& v, const char* name) {
    for (const auto& e : v) if (!std::strcmp(e.extensionName, name)) return true;
    return false;
}

} // namespace

const std::vector<VkExtensionProperties>& vogl_instance_extension_list() {
    static const std::vector<VkExtensionProperties> v = {
        ext("VK_KHR_surface", 25),
        ext("VK_KHR_xlib_surface", 6),
        ext("VK_KHR_xcb_surface", 6),
        ext("VK_KHR_get_physical_device_properties2", 2),
        ext("VK_KHR_get_surface_capabilities2", 1),
        ext("VK_KHR_device_group_creation", 1),
    };
    return v;
}

const std::vector<VkExtensionProperties>& vogl_device_extension_list() {
    static const std::vector<VkExtensionProperties> v = {
        ext("VK_KHR_swapchain", 70),
        ext("VK_KHR_maintenance1", 2),
        ext("VK_KHR_maintenance2", 1),
        ext("VK_KHR_maintenance3", 1),
        ext("VK_KHR_dedicated_allocation", 3),
        ext("VK_KHR_get_memory_requirements2", 1),
        ext("VK_KHR_bind_memory2", 1),
        ext("VK_KHR_descriptor_update_template", 1),
        ext("VK_KHR_sampler_mirror_clamp_to_edge", 3),
        ext("VK_KHR_storage_buffer_storage_class", 1),
        ext("VK_KHR_relaxed_block_layout", 1),
        ext("VK_KHR_device_group", 4),
    };
    return v;
}

bool vogl_instance_extension_supported(const char* name) { return name && contains(vogl_instance_extension_list(), name); }
bool vogl_device_extension_supported(const char* name) { return name && contains(vogl_device_extension_list(), name); }

// ── Фичи ядра 1.1 в цепочке CreateDevice ────────────────────────────────

// ── Агрегатные структуры фич ядра 1.1/1.2/1.3 ───────────────────────────────
// Все поля после sType/pNext — VkBool32. VulkBridge честно сообщает только то,
// что реально реализовано (samplerMirrorClampToEdge через расширение).
namespace {
template <class S> size_t bool_count() { return (sizeof(S) - offsetof(S, pNext) - sizeof(void*)) / sizeof(VkBool32); }
template <class S> VkBool32* bools(S* s) { return reinterpret_cast<VkBool32*>(reinterpret_cast<char*>(s) + offsetof(S, pNext) + sizeof(void*)); }
template <class S> const VkBool32* bools(const S* s) { return reinterpret_cast<const VkBool32*>(reinterpret_cast<const char*>(s) + offsetof(S, pNext) + sizeof(void*)); }
// Типизированное заполнение: без чтения sType через VkBaseOutStructure*
// (иначе strict aliasing при -O2 даёт неверный sType, см. CHANGELOG 0.2.5).
template <class S> void fill_supported(S* f) {
    std::fill_n(bools(f), bool_count<S>(), VK_FALSE);
    if constexpr (std::is_same_v<S, VkPhysicalDeviceVulkan12Features>)
        f->samplerMirrorClampToEdge = VK_TRUE;
}
void fill_supported_aggregate(VkBaseOutStructure* n) {
    VkStructureType t;
    std::memcpy(&t, n, sizeof t);
    switch (t) {
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES:
        fill_supported(reinterpret_cast<VkPhysicalDeviceVulkan11Features*>(n)); break;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES:
        fill_supported(reinterpret_cast<VkPhysicalDeviceVulkan12Features*>(n)); break;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES:
        fill_supported(reinterpret_cast<VkPhysicalDeviceVulkan13Features*>(n)); break;
    default: break;
    }
}
template <class S>
bool aggregate_ok(const VkBaseInStructure* node, const char** what, const char* name) {
    S sup{};
    fill_supported(&sup);
    const VkBool32* req = bools(reinterpret_cast<const S*>(node));
    const VkBool32* have = bools(&sup);
    for (size_t i = 0; i < bool_count<S>(); ++i)
        if (req[i] && !have[i]) {
            static thread_local char buf[96];
            std::snprintf(buf, sizeof buf, "%s field #%zu", name, i);
            if (what) *what = buf;
            return false;
        }
    return true;
}
} // namespace

bool vogl_is_core11_feature_struct(VkStructureType t) {
    switch (t) {
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES:
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_16BIT_STORAGE_FEATURES:
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VARIABLE_POINTERS_FEATURES:
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROTECTED_MEMORY_FEATURES:
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_YCBCR_CONVERSION_FEATURES:
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES:
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES:
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES:
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES:
        return true;
    default:
        return false;
    }
}

bool vogl_core11_features_supported(const VkBaseInStructure* node, const char** what) {
    auto bad = [&](const char* n) { if (what) *what = n; return false; };
    switch (node->sType) {
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES:
        return aggregate_ok<VkPhysicalDeviceVulkan11Features>(node, what, "VkPhysicalDeviceVulkan11Features");
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES:
        return aggregate_ok<VkPhysicalDeviceVulkan12Features>(node, what, "VkPhysicalDeviceVulkan12Features");
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES:
        return aggregate_ok<VkPhysicalDeviceVulkan13Features>(node, what, "VkPhysicalDeviceVulkan13Features");
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES: {
        const auto* f = reinterpret_cast<const VkPhysicalDeviceMultiviewFeatures*>(node);
        if (f->multiview) return bad("multiview");
        if (f->multiviewGeometryShader) return bad("multiviewGeometryShader");
        if (f->multiviewTessellationShader) return bad("multiviewTessellationShader");
        return true;
    }
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_16BIT_STORAGE_FEATURES: {
        const auto* f = reinterpret_cast<const VkPhysicalDevice16BitStorageFeatures*>(node);
        if (f->storageBuffer16BitAccess) return bad("storageBuffer16BitAccess");
        if (f->uniformAndStorageBuffer16BitAccess) return bad("uniformAndStorageBuffer16BitAccess");
        if (f->storagePushConstant16) return bad("storagePushConstant16");
        if (f->storageInputOutput16) return bad("storageInputOutput16");
        return true;
    }
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VARIABLE_POINTERS_FEATURES: {
        const auto* f = reinterpret_cast<const VkPhysicalDeviceVariablePointersFeatures*>(node);
        if (f->variablePointersStorageBuffer) return bad("variablePointersStorageBuffer");
        if (f->variablePointers) return bad("variablePointers");
        return true;
    }
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROTECTED_MEMORY_FEATURES:
        return reinterpret_cast<const VkPhysicalDeviceProtectedMemoryFeatures*>(node)->protectedMemory ? bad("protectedMemory") : true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_YCBCR_CONVERSION_FEATURES:
        return reinterpret_cast<const VkPhysicalDeviceSamplerYcbcrConversionFeatures*>(node)->samplerYcbcrConversion ? bad("samplerYcbcrConversion") : true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES:
        return reinterpret_cast<const VkPhysicalDeviceShaderDrawParametersFeatures*>(node)->shaderDrawParameters ? bad("shaderDrawParameters") : true;
    default:
        return true;
    }
}

// ═════════════════════════════════════════════════════════════════════════════
// Physical device *2
// ═════════════════════════════════════════════════════════════════════════════

void VKAPI_CALL vogl_GetPhysicalDeviceProperties2(VkPhysicalDevice d, VkPhysicalDeviceProperties2* p) {
    vogl_log_call(__func__);
    if (!d || !p) return;
    const VoglPhysicalDevice* phys = phys_of(d);
    p->properties = phys->properties;

    for (auto [n, n_guard] = vb_pnext_begin<VkBaseOutStructure>(p->pNext); n_guard.admit(n, __func__); n = n->pNext) {
        switch (n->sType) {
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES: {
            // Subgroup-операции не поддерживаются: честно сообщаем «нет».
            auto* s = reinterpret_cast<VkPhysicalDeviceSubgroupProperties*>(n);
            s->subgroupSize = 1;
            s->supportedStages = 0;
            s->supportedOperations = 0;
            s->quadOperationsInAllStages = VK_FALSE;
            break;
        }
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_POINT_CLIPPING_PROPERTIES:
            reinterpret_cast<VkPhysicalDevicePointClippingProperties*>(n)->pointClippingBehavior =
                VK_POINT_CLIPPING_BEHAVIOR_ALL_CLIP_PLANES;
            break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_3_PROPERTIES: {
            auto* s = reinterpret_cast<VkPhysicalDeviceMaintenance3Properties*>(n);
            s->maxPerSetDescriptors = 1u << 20;
            s->maxMemoryAllocationSize = std::max<VkDeviceSize>(phys->memory.memoryHeaps[0].size, 1u << 20);
            break;
        }
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES: {
            auto* s = reinterpret_cast<VkPhysicalDeviceIDProperties*>(n);
            std::memset(s->deviceUUID, 0, VK_UUID_SIZE);
            std::memset(s->driverUUID, 0, VK_UUID_SIZE);
            std::memset(s->deviceLUID, 0, VK_LUID_SIZE);
            // deviceUUID: vendor/device + хэш строки GL; driverUUID: тег VulkBridge.
            const uint32_t ids[2] = {phys->properties.vendorID, phys->properties.deviceID};
            std::memcpy(s->deviceUUID, ids, sizeof ids);
            std::memcpy(s->deviceUUID + 8, phys->properties.pipelineCacheUUID, 8);
            std::memcpy(s->driverUUID, "VulkBridge", 10);
            s->deviceNodeMask = 0;
            s->deviceLUIDValid = VK_FALSE;
            break;
        }
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_PROPERTIES: {
            auto* s = reinterpret_cast<VkPhysicalDeviceMultiviewProperties*>(n);
            s->maxMultiviewViewCount = 0;
            s->maxMultiviewInstanceIndex = 0;
            break;
        }
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROTECTED_MEMORY_PROPERTIES:
            reinterpret_cast<VkPhysicalDeviceProtectedMemoryProperties*>(n)->protectedNoFault = VK_FALSE;
            break;
        // Агрегатные свойства 1.1/1.2/1.3 и VK_KHR_driver_properties.
        // Раньше молча пропускались, и в полях оставался мусор из стека приложения.
        // Значения консервативные: ничего не заявляется сверх реализованного.
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES: {
            auto* s = reinterpret_cast<VkPhysicalDeviceVulkan11Properties*>(n);
            void* next = s->pNext;
            std::memset(s, 0, sizeof *s);
            s->sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES;
            s->pNext = next;
            const uint32_t ids[2] = {phys->properties.vendorID, phys->properties.deviceID};
            std::memcpy(s->deviceUUID, ids, sizeof ids);
            std::memcpy(s->deviceUUID + 8, phys->properties.pipelineCacheUUID, 8);
            std::memcpy(s->driverUUID, "VulkBridge", 10);
            s->subgroupSize = 1;
            s->pointClippingBehavior = VK_POINT_CLIPPING_BEHAVIOR_ALL_CLIP_PLANES;
            s->maxPerSetDescriptors = 1u << 20;
            s->maxMemoryAllocationSize = std::max<VkDeviceSize>(phys->memory.memoryHeaps[0].size, 1u << 20);
            break;
        }
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES: {
            auto* s = reinterpret_cast<VkPhysicalDeviceVulkan12Properties*>(n);
            void* next = s->pNext;
            std::memset(s, 0, sizeof *s);
            s->sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES;
            s->pNext = next;
            std::snprintf(s->driverName, VK_MAX_DRIVER_NAME_SIZE, "VulkBridge");
            std::snprintf(s->driverInfo, VK_MAX_DRIVER_INFO_SIZE, "Vulkan over OpenGL (non-conformant)");
            // driverID = 0, conformanceVersion = 0.0.0.0: драйвер не конформный.
            s->denormBehaviorIndependence = VK_SHADER_FLOAT_CONTROLS_INDEPENDENCE_NONE;
            s->roundingModeIndependence = VK_SHADER_FLOAT_CONTROLS_INDEPENDENCE_NONE;
            s->framebufferIntegerColorSampleCounts = VK_SAMPLE_COUNT_1_BIT;
            break;
        }
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES: {
            auto* s = reinterpret_cast<VkPhysicalDeviceVulkan13Properties*>(n);
            void* next = s->pNext;
            std::memset(s, 0, sizeof *s);
            s->sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES;
            s->pNext = next;
            s->minSubgroupSize = 1;
            s->maxSubgroupSize = 1;
            s->maxBufferSize = std::max<VkDeviceSize>(phys->memory.memoryHeaps[0].size, 1u << 20);
            break;
        }
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES: {
            auto* s = reinterpret_cast<VkPhysicalDeviceDriverProperties*>(n);
            s->driverID = static_cast<VkDriverId>(0);
            std::memset(s->driverName, 0, VK_MAX_DRIVER_NAME_SIZE);
            std::memset(s->driverInfo, 0, VK_MAX_DRIVER_INFO_SIZE);
            std::snprintf(s->driverName, VK_MAX_DRIVER_NAME_SIZE, "VulkBridge");
            std::snprintf(s->driverInfo, VK_MAX_DRIVER_INFO_SIZE, "Vulkan over OpenGL (non-conformant)");
            s->conformanceVersion = {0, 0, 0, 0};
            break;
        }
        default:
            break;   // неизвестная структура — по спецификации пропускаем
        }
    }
}

void VKAPI_CALL vogl_GetPhysicalDeviceFeatures2(VkPhysicalDevice d, VkPhysicalDeviceFeatures2* p) {
    vogl_log_call(__func__);
    if (!d || !p) return;
    p->features = phys_of(d)->features;

    for (auto [n, n_guard] = vb_pnext_begin<VkBaseOutStructure>(p->pNext); n_guard.admit(n, __func__); n = n->pNext) {
        switch (n->sType) {
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES: {
            auto* f = reinterpret_cast<VkPhysicalDeviceMultiviewFeatures*>(n);
            f->multiview = f->multiviewGeometryShader = f->multiviewTessellationShader = VK_FALSE;
            break;
        }
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_16BIT_STORAGE_FEATURES: {
            auto* f = reinterpret_cast<VkPhysicalDevice16BitStorageFeatures*>(n);
            f->storageBuffer16BitAccess = f->uniformAndStorageBuffer16BitAccess =
                f->storagePushConstant16 = f->storageInputOutput16 = VK_FALSE;
            break;
        }
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VARIABLE_POINTERS_FEATURES: {
            auto* f = reinterpret_cast<VkPhysicalDeviceVariablePointersFeatures*>(n);
            f->variablePointersStorageBuffer = f->variablePointers = VK_FALSE;
            break;
        }
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROTECTED_MEMORY_FEATURES:
            reinterpret_cast<VkPhysicalDeviceProtectedMemoryFeatures*>(n)->protectedMemory = VK_FALSE;
            break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_YCBCR_CONVERSION_FEATURES:
            reinterpret_cast<VkPhysicalDeviceSamplerYcbcrConversionFeatures*>(n)->samplerYcbcrConversion = VK_FALSE;
            break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES:
            reinterpret_cast<VkPhysicalDeviceShaderDrawParametersFeatures*>(n)->shaderDrawParameters = VK_FALSE;
            break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES:
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES:
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES:
            fill_supported_aggregate(n);
            break;
        default:
            break;
        }
    }
}

void VKAPI_CALL vogl_GetPhysicalDeviceFormatProperties2(VkPhysicalDevice d, VkFormat format, VkFormatProperties2* p) {
    vogl_log_call(__func__);
    if (d && p) p->formatProperties = vogl_format_properties(phys_of(d), format);
}

VkResult VKAPI_CALL vogl_GetPhysicalDeviceImageFormatProperties2(
    VkPhysicalDevice d, const VkPhysicalDeviceImageFormatInfo2* info, VkImageFormatProperties2* p)
{
    vogl_log_call(__func__);
    if (!d || !info || !p) return VK_ERROR_INITIALIZATION_FAILED;

    // Внешняя память (dma-buf, opaque fd) не поддерживается.
    for (auto [n, n_guard] = vb_pnext_begin<const VkBaseInStructure>(info->pNext); n_guard.admit(n, __func__); n = n->pNext) {
        if (n->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO &&
            reinterpret_cast<const VkPhysicalDeviceExternalImageFormatInfo*>(n)->handleType != 0)
            return VK_ERROR_FORMAT_NOT_SUPPORTED;
    }
    const VkResult r = vogl_GetPhysicalDeviceImageFormatProperties(
        d, info->format, info->type, info->tiling, info->usage, info->flags, &p->imageFormatProperties);
    for (auto [n, n_guard] = vb_pnext_begin<VkBaseOutStructure>(p->pNext); n_guard.admit(n, __func__); n = n->pNext) {
        if (n->sType == VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES)
            reinterpret_cast<VkExternalImageFormatProperties*>(n)->externalMemoryProperties = {};
    }
    return r;
}

void VKAPI_CALL vogl_GetPhysicalDeviceQueueFamilyProperties2(
    VkPhysicalDevice d, uint32_t* pCount, VkQueueFamilyProperties2* p)
{
    vogl_log_call(__func__);
    if (!d || !pCount) return;
    if (!p) { *pCount = 1; return; }
    if (*pCount >= 1) { p[0].queueFamilyProperties = phys_of(d)->queue_family; *pCount = 1; }
    else *pCount = 0;
}

void VKAPI_CALL vogl_GetPhysicalDeviceMemoryProperties2(VkPhysicalDevice d, VkPhysicalDeviceMemoryProperties2* p) {
    vogl_log_call(__func__);
    if (d && p) p->memoryProperties = phys_of(d)->memory;
}

void VKAPI_CALL vogl_GetPhysicalDeviceSparseImageFormatProperties2(
    VkPhysicalDevice, const VkPhysicalDeviceSparseImageFormatInfo2*, uint32_t* pCount, VkSparseImageFormatProperties2*)
{
    vogl_log_call(__func__);
    if (pCount) *pCount = 0;    // sparse не поддерживается
}

void VKAPI_CALL vogl_GetPhysicalDeviceExternalBufferProperties(
    VkPhysicalDevice, const VkPhysicalDeviceExternalBufferInfo*, VkExternalBufferProperties* p)
{
    vogl_log_call(__func__);
    if (p) p->externalMemoryProperties = {};      // ни один тип внешней памяти не поддержан
}

void VKAPI_CALL vogl_GetPhysicalDeviceExternalFenceProperties(
    VkPhysicalDevice, const VkPhysicalDeviceExternalFenceInfo*, VkExternalFenceProperties* p)
{
    vogl_log_call(__func__);
    if (!p) return;
    p->exportFromImportedHandleTypes = 0;
    p->compatibleHandleTypes = 0;
    p->externalFenceFeatures = 0;
}

void VKAPI_CALL vogl_GetPhysicalDeviceExternalSemaphoreProperties(
    VkPhysicalDevice, const VkPhysicalDeviceExternalSemaphoreInfo*, VkExternalSemaphoreProperties* p)
{
    vogl_log_call(__func__);
    if (!p) return;
    p->exportFromImportedHandleTypes = 0;
    p->compatibleHandleTypes = 0;
    p->externalSemaphoreFeatures = 0;
}

VkResult VKAPI_CALL vogl_EnumeratePhysicalDeviceGroups(
    VkInstance instance, uint32_t* pCount, VkPhysicalDeviceGroupProperties* p)
{
    vogl_log_call(__func__);
    if (!instance || !pCount) return VK_ERROR_INITIALIZATION_FAILED;
    auto* inst = vogl_from<VoglInstance>(instance);
    const uint32_t total = static_cast<uint32_t>(inst->physical_devices.size());
    if (!p) { *pCount = total; return VK_SUCCESS; }
    const uint32_t n = std::min(*pCount, total);
    for (uint32_t i = 0; i < n; ++i) {
        p[i].physicalDeviceCount = 1;
        std::memset(p[i].physicalDevices, 0, sizeof(p[i].physicalDevices));
        p[i].physicalDevices[0] = vogl_to<VkPhysicalDevice>(inst->physical_devices[i]);
        p[i].subsetAllocation = VK_FALSE;
    }
    *pCount = n;
    return n < total ? VK_INCOMPLETE : VK_SUCCESS;
}

// ═════════════════════════════════════════════════════════════════════════════
// VK_KHR_get_surface_capabilities2
// ═════════════════════════════════════════════════════════════════════════════

VkResult VKAPI_CALL vogl_GetPhysicalDeviceSurfaceCapabilities2KHR(
    VkPhysicalDevice d, const VkPhysicalDeviceSurfaceInfo2KHR* info, VkSurfaceCapabilities2KHR* p)
{
    vogl_log_call(__func__);
    if (!d || !info || !p) return VK_ERROR_INITIALIZATION_FAILED;
    return vogl_GetPhysicalDeviceSurfaceCapabilitiesKHR(d, info->surface, &p->surfaceCapabilities);
}

VkResult VKAPI_CALL vogl_GetPhysicalDeviceSurfaceFormats2KHR(
    VkPhysicalDevice d, const VkPhysicalDeviceSurfaceInfo2KHR* info, uint32_t* pCount, VkSurfaceFormat2KHR* p)
{
    vogl_log_call(__func__);
    if (!d || !info || !pCount) return VK_ERROR_INITIALIZATION_FAILED;
    uint32_t total = 0;
    VkResult r = vogl_GetPhysicalDeviceSurfaceFormatsKHR(d, info->surface, &total, nullptr);
    if (r != VK_SUCCESS) return r;
    if (!p) { *pCount = total; return VK_SUCCESS; }
    std::vector<VkSurfaceFormatKHR> tmp(total);
    r = vogl_GetPhysicalDeviceSurfaceFormatsKHR(d, info->surface, &total, tmp.data());
    if (r < 0) return r;
    const uint32_t n = std::min(*pCount, total);
    for (uint32_t i = 0; i < n; ++i) p[i].surfaceFormat = tmp[i];
    *pCount = n;
    return n < total ? VK_INCOMPLETE : VK_SUCCESS;
}

VkResult VKAPI_CALL vogl_AcquireNextImage2KHR(
    VkDevice device, const VkAcquireNextImageInfoKHR* info, uint32_t* pImageIndex)
{
    vogl_log_call(__func__);
    if (!device || !info || !pImageIndex) return VK_ERROR_INITIALIZATION_FAILED;
    return vogl_AcquireNextImageKHR(device, info->swapchain, info->timeout, info->semaphore, info->fence, pImageIndex);
}

// ═════════════════════════════════════════════════════════════════════════════
// Память: *2, dedicated allocation, bind_memory2
// ═════════════════════════════════════════════════════════════════════════════

namespace {
void fill_dedicated(VkMemoryRequirements2* p) {
    for (auto [n, n_guard] = vb_pnext_begin<VkBaseOutStructure>(p->pNext); n_guard.admit(n, __func__); n = n->pNext) {
        if (n->sType == VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS) {
            auto* d = reinterpret_cast<VkMemoryDedicatedRequirements*>(n);
            d->prefersDedicatedAllocation = VK_FALSE;   // GL не выигрывает от dedicated-аллокаций
            d->requiresDedicatedAllocation = VK_FALSE;
        }
    }
}
} // namespace

void VKAPI_CALL vogl_GetBufferMemoryRequirements2(
    VkDevice device, const VkBufferMemoryRequirementsInfo2* info, VkMemoryRequirements2* p)
{
    vogl_log_call(__func__);
    if (!device || !info || !p) return;
    vogl_GetBufferMemoryRequirements(device, info->buffer, &p->memoryRequirements);
    fill_dedicated(p);
}

void VKAPI_CALL vogl_GetImageMemoryRequirements2(
    VkDevice device, const VkImageMemoryRequirementsInfo2* info, VkMemoryRequirements2* p)
{
    vogl_log_call(__func__);
    if (!device || !info || !p) return;
    vogl_GetImageMemoryRequirements(device, info->image, &p->memoryRequirements);
    fill_dedicated(p);
}

void VKAPI_CALL vogl_GetImageSparseMemoryRequirements2(
    VkDevice, const VkImageSparseMemoryRequirementsInfo2*, uint32_t* pCount, VkSparseImageMemoryRequirements2*)
{
    vogl_log_call(__func__);
    if (pCount) *pCount = 0;
}

VkResult VKAPI_CALL vogl_BindBufferMemory2(VkDevice device, uint32_t count, const VkBindBufferMemoryInfo* infos) {
    vogl_log_call(__func__);
    if (!device || (count && !infos)) return VK_ERROR_INITIALIZATION_FAILED;
    for (uint32_t i = 0; i < count; ++i) {
        const VkResult r = vogl_BindBufferMemory(device, infos[i].buffer, infos[i].memory, infos[i].memoryOffset);
        if (r != VK_SUCCESS) return r;
    }
    return VK_SUCCESS;
}

VkResult VKAPI_CALL vogl_BindImageMemory2(VkDevice device, uint32_t count, const VkBindImageMemoryInfo* infos) {
    vogl_log_call(__func__);
    if (!device || (count && !infos)) return VK_ERROR_INITIALIZATION_FAILED;
    for (uint32_t i = 0; i < count; ++i) {
        // Привязка к swapchain-изображению (VkBindImageMemorySwapchainInfoKHR) и
        // multi-planar изображения не поддерживаются.
        for (auto [n, n_guard] = vb_pnext_begin<const VkBaseInStructure>(infos[i].pNext); n_guard.admit(n, __func__); n = n->pNext) {
            if (n->sType == VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_SWAPCHAIN_INFO_KHR ||
                n->sType == VK_STRUCTURE_TYPE_BIND_IMAGE_PLANE_MEMORY_INFO) {
                vogl_log_warn("vkBindImageMemory2: pNext sType=%d не поддерживается", static_cast<int>(n->sType));
                return VK_ERROR_FEATURE_NOT_PRESENT;
            }
        }
        const VkResult r = vogl_BindImageMemory(device, infos[i].image, infos[i].memory, infos[i].memoryOffset);
        if (r != VK_SUCCESS) return r;
    }
    return VK_SUCCESS;
}

// ═════════════════════════════════════════════════════════════════════════════
// Прочее ядро 1.1 / maintenance*
// ═════════════════════════════════════════════════════════════════════════════

// Пулы команд у нас не удерживают освобождаемую память драйвера: trim — подсказка,
// и отсутствие действия здесь корректно.
void VKAPI_CALL vogl_TrimCommandPool(VkDevice, VkCommandPool, VkCommandPoolTrimFlags) {
    vogl_log_call(__func__);
}

void VKAPI_CALL vogl_GetDeviceQueue2(VkDevice device, const VkDeviceQueueInfo2* info, VkQueue* pQueue) {
    vogl_log_call(__func__);
    if (!device || !info || !pQueue) return;
    *pQueue = VK_NULL_HANDLE;
    if (info->flags != 0) return;     // protected-очередей нет
    vogl_GetDeviceQueue(device, info->queueFamilyIndex, info->queueIndex, pQueue);
}

void VKAPI_CALL vogl_GetDescriptorSetLayoutSupport(
    VkDevice, const VkDescriptorSetLayoutCreateInfo*, VkDescriptorSetLayoutSupport* p)
{
    vogl_log_call(__func__);
    if (p) p->supported = VK_TRUE;    // CreateDescriptorSetLayout не имеет ограничений, кроме памяти
}

VkResult VKAPI_CALL vogl_CreateSamplerYcbcrConversion(
    VkDevice, const VkSamplerYcbcrConversionCreateInfo*, const VkAllocationCallbacks*, VkSamplerYcbcrConversion* p)
{
    vogl_log_call(__func__);
    if (p) *p = VK_NULL_HANDLE;
    vogl_log_warn("vkCreateSamplerYcbcrConversion: samplerYcbcrConversion не поддерживается");
    return VK_ERROR_FEATURE_NOT_PRESENT;
}

void VKAPI_CALL vogl_DestroySamplerYcbcrConversion(VkDevice, VkSamplerYcbcrConversion, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
}

void VKAPI_CALL vogl_GetDeviceGroupPeerMemoryFeatures(
    VkDevice, uint32_t, uint32_t, uint32_t, VkPeerMemoryFeatureFlags* p)
{
    vogl_log_call(__func__);
    if (p) *p = 0;       // единственное устройство в группе: peer-доступа нет
}

// Device mask допустим только при device group из нескольких устройств;
// с одним устройством mask == 1 и команда ничего не меняет.
void VKAPI_CALL vogl_CmdSetDeviceMask(VkCommandBuffer, uint32_t) {
    vogl_log_call(__func__);
}

void VKAPI_CALL vogl_CmdDispatchBase(
    VkCommandBuffer cb, uint32_t bx, uint32_t by, uint32_t bz, uint32_t x, uint32_t y, uint32_t z)
{
    vogl_log_call(__func__);
    if (bx || by || bz) {
        // gl_WorkGroupID с ненулевой базой в GL не выразить без перекомпиляции шейдера.
        vogl_log_warn("vkCmdDispatchBase: ненулевой baseGroup (%u,%u,%u) не поддерживается — dispatch пропущен", bx, by, bz);
        return;
    }
    vogl_CmdDispatch(cb, x, y, z);
}

// ═════════════════════════════════════════════════════════════════════════════
// VK_KHR_descriptor_update_template
// ═════════════════════════════════════════════════════════════════════════════

struct VoglDescriptorUpdateTemplate {
    std::vector<VkDescriptorUpdateTemplateEntry> entries;
};

VkResult VKAPI_CALL vogl_CreateDescriptorUpdateTemplate(
    VkDevice device, const VkDescriptorUpdateTemplateCreateInfo* ci, const VkAllocationCallbacks*,
    VkDescriptorUpdateTemplate* pTemplate)
{
    vogl_log_call(__func__);
    if (!device || !ci || !pTemplate) return VK_ERROR_INITIALIZATION_FAILED;
    *pTemplate = VK_NULL_HANDLE;
    if (ci->templateType != VK_DESCRIPTOR_UPDATE_TEMPLATE_TYPE_DESCRIPTOR_SET) {
        vogl_log_warn("vkCreateDescriptorUpdateTemplate: push-descriptor шаблоны не поддерживаются");
        return VK_ERROR_FEATURE_NOT_PRESENT;
    }
    auto* t = new (std::nothrow) VoglDescriptorUpdateTemplate();
    if (!t) return VK_ERROR_OUT_OF_HOST_MEMORY;
    t->entries.assign(ci->pDescriptorUpdateEntries, ci->pDescriptorUpdateEntries + ci->descriptorUpdateEntryCount);
    *pTemplate = vogl_to<VkDescriptorUpdateTemplate>(t);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_DestroyDescriptorUpdateTemplate(
    VkDevice, VkDescriptorUpdateTemplate tmpl, const VkAllocationCallbacks*)
{
    vogl_log_call(__func__);
    delete reinterpret_cast<VoglDescriptorUpdateTemplate*>(tmpl);
}

void VKAPI_CALL vogl_UpdateDescriptorSetWithTemplate(
    VkDevice device, VkDescriptorSet set, VkDescriptorUpdateTemplate tmpl, const void* data)
{
    vogl_log_call(__func__);
    if (!device || !set || !tmpl || !data) return;
    const auto* t = reinterpret_cast<const VoglDescriptorUpdateTemplate*>(tmpl);
    const auto* base = static_cast<const uint8_t*>(data);
    const size_t n = t->entries.size();

    std::vector<VkWriteDescriptorSet> writes(n);
    std::vector<std::vector<VkDescriptorImageInfo>> images(n);
    std::vector<std::vector<VkDescriptorBufferInfo>> buffers(n);
    std::vector<std::vector<VkBufferView>> views(n);

    for (size_t i = 0; i < n; ++i) {
        const auto& e = t->entries[i];
        VkWriteDescriptorSet& w = writes[i];
        w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstSet = set;
        w.dstBinding = e.dstBinding;
        w.dstArrayElement = e.dstArrayElement;
        w.descriptorCount = e.descriptorCount;
        w.descriptorType = e.descriptorType;

        switch (e.descriptorType) {
        case VK_DESCRIPTOR_TYPE_SAMPLER:
        case VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:
        case VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
        case VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:
        case VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT:
            images[i].resize(e.descriptorCount);
            for (uint32_t j = 0; j < e.descriptorCount; ++j)
                std::memcpy(&images[i][j], base + e.offset + static_cast<size_t>(j) * e.stride, sizeof(VkDescriptorImageInfo));
            w.pImageInfo = images[i].data();
            break;
        case VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER:
        case VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER:
            views[i].resize(e.descriptorCount);
            for (uint32_t j = 0; j < e.descriptorCount; ++j)
                std::memcpy(&views[i][j], base + e.offset + static_cast<size_t>(j) * e.stride, sizeof(VkBufferView));
            w.pTexelBufferView = views[i].data();
            break;
        case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
        case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:
        case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC:
        case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC:
            buffers[i].resize(e.descriptorCount);
            for (uint32_t j = 0; j < e.descriptorCount; ++j)
                std::memcpy(&buffers[i][j], base + e.offset + static_cast<size_t>(j) * e.stride, sizeof(VkDescriptorBufferInfo));
            w.pBufferInfo = buffers[i].data();
            break;
        default:
            vogl_log_warn("UpdateDescriptorSetWithTemplate: тип дескриптора %d не поддерживается",
                           static_cast<int>(e.descriptorType));
            w.descriptorCount = 0;
            break;
        }
    }
    vogl_UpdateDescriptorSets(device, static_cast<uint32_t>(n), writes.data(), 0, nullptr);
}
