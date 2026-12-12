// vogl_probe — быстрая диагностика ICD через Vulkan Loader:
// instance → physical device → свойства/лимиты/форматы/память → device → очередь.
#include <vulkan/vulkan.h>
#include <cstdio>
#include <cstring>
#include <vector>

#define STEP(expr, code) do { VkResult r_ = (expr); if (r_ != VK_SUCCESS) { \
    std::fprintf(stderr, "FAIL %s -> %d\n", #expr, static_cast<int>(r_)); return code; } } while (0)

int main() {
    uint32_t loader_version = VK_API_VERSION_1_0;
    if (vkEnumerateInstanceVersion) vkEnumerateInstanceVersion(&loader_version);
    std::printf("Loader API: %u.%u.%u\n", VK_VERSION_MAJOR(loader_version),
                VK_VERSION_MINOR(loader_version), VK_VERSION_PATCH(loader_version));

    uint32_t ext_count = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &ext_count, nullptr);
    std::vector<VkExtensionProperties> exts(ext_count);
    vkEnumerateInstanceExtensionProperties(nullptr, &ext_count, exts.data());
    std::printf("Instance extensions (%u):\n", ext_count);
    for (auto& e : exts) std::printf("  %s v%u\n", e.extensionName, e.specVersion);

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "VOGL probe"; app.apiVersion = VK_API_VERSION_1_0;
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &app;
    VkInstance instance;
    STEP(vkCreateInstance(&ci, nullptr, &instance), 11);

    uint32_t n = 0;
    STEP(vkEnumeratePhysicalDevices(instance, &n, nullptr), 12);
    if (!n) { std::fprintf(stderr, "нет физических устройств\n"); return 12; }
    std::vector<VkPhysicalDevice> devs(n);
    STEP(vkEnumeratePhysicalDevices(instance, &n, devs.data()), 13);

    VkPhysicalDeviceProperties p;
    vkGetPhysicalDeviceProperties(devs[0], &p);
    std::printf("Device: %s (vendor=%04x device=%04x, API %u.%u.%u)\n", p.deviceName, p.vendorID, p.deviceID,
                VK_VERSION_MAJOR(p.apiVersion), VK_VERSION_MINOR(p.apiVersion), VK_VERSION_PATCH(p.apiVersion));
    const auto& L = p.limits;
    std::printf("Limits: image2D=%u, ubo=%u, ssbo=%u, push=%u, samples(color)=0x%x, anisotropy=%.0f\n",
                L.maxImageDimension2D, L.maxUniformBufferRange, L.maxStorageBufferRange,
                L.maxPushConstantsSize, L.framebufferColorSampleCounts, L.maxSamplerAnisotropy);
    std::printf("        ubo_align=%llu ssbo_align=%llu viewports=%u attachments=%u\n",
                static_cast<unsigned long long>(L.minUniformBufferOffsetAlignment),
                static_cast<unsigned long long>(L.minStorageBufferOffsetAlignment),
                L.maxViewports, L.maxColorAttachments);

    VkPhysicalDeviceFeatures f;
    vkGetPhysicalDeviceFeatures(devs[0], &f);
    std::printf("Features: geometry=%u tess=%u BC=%u aniso=%u indepBlend=%u multiDrawIndirect=%u\n",
                f.geometryShader, f.tessellationShader, f.textureCompressionBC, f.samplerAnisotropy,
                f.independentBlend, f.multiDrawIndirect);

    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(devs[0], &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i)
        std::printf("MemType %u: heap %u flags 0x%x\n", i, mp.memoryTypes[i].heapIndex, mp.memoryTypes[i].propertyFlags);

    const VkFormat fmts[] = {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_D32_SFLOAT,
                             VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_BC3_UNORM_BLOCK, VK_FORMAT_BC7_UNORM_BLOCK,
                             VK_FORMAT_R16G16B16A16_SFLOAT};
    for (VkFormat fm : fmts) {
        VkFormatProperties fp;
        vkGetPhysicalDeviceFormatProperties(devs[0], fm, &fp);
        std::printf("Format %3d: optimal=0x%05x buffer=0x%05x\n", static_cast<int>(fm),
                    fp.optimalTilingFeatures, fp.bufferFeatures);
    }

    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = 0; qci.queueCount = 1; qci.pQueuePriorities = &prio;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.queueCreateInfoCount = 1; dci.pQueueCreateInfos = &qci;
    VkDevice device;
    STEP(vkCreateDevice(devs[0], &dci, nullptr, &device), 14);
    VkQueue q;
    vkGetDeviceQueue(device, 0, 0, &q);
    if (!q) { std::fprintf(stderr, "vkGetDeviceQueue вернул NULL\n"); return 15; }
    STEP(vkDeviceWaitIdle(device), 16);
    vkDestroyDevice(device, nullptr);
    vkDestroyInstance(instance, nullptr);
    std::printf("vogl_probe: OK\n");
    return 0;
}
