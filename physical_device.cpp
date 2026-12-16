// ─────────────────────────────────────────────────────────────────────────────
// physical_device.cpp — свойства, лимиты и фичи физического устройства,
//                       вычисляемые из реальных возможностей OpenGL.
// ─────────────────────────────────────────────────────────────────────────────

#include "gl_context.hpp"
#include "formats.hpp"
#include "vulkan11.hpp"
#include <unordered_set>
#include <unistd.h>

namespace {

GLint geti(GLenum p) { GLint v = 0; glGetIntegerv(p, &v); return v; }
GLint getii(GLenum p, GLuint i) { GLint v = 0; glGetIntegeri_v(p, i, &v); return v; }
GLfloat getf(GLenum p) { GLfloat v = 0; glGetFloatv(p, &v); return v; }

uint32_t sample_mask_for(GLenum internal) {
    uint32_t mask = 1;
    GLint n = 0;
    glGetInternalformativ(GL_TEXTURE_2D_MULTISAMPLE, internal, GL_NUM_SAMPLE_COUNTS, 1, &n);
    if (n > 0 && n <= 32) {
        GLint samples[32] = {};
        glGetInternalformativ(GL_TEXTURE_2D_MULTISAMPLE, internal, GL_SAMPLES, n, samples);
        for (GLint i = 0; i < n; ++i) {
            const int s = samples[i];
            if (s == 2 || s == 4 || s == 8 || s == 16)
                mask |= static_cast<uint32_t>(s);
        }
    }
    return mask;
}

} // namespace

void vogl_physical_device_query_gl(VoglPhysicalDevice* phys) {
    VoglGLCaps& c = phys->caps;
    const char* ver = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    const char* ren = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    const char* ven = reinterpret_cast<const char*>(glGetString(GL_VENDOR));
    const char* sl  = reinterpret_cast<const char*>(glGetString(GL_SHADING_LANGUAGE_VERSION));
    phys->gl_version  = ver ? ver : "";
    phys->gl_renderer = ren ? ren : "";
    phys->gl_vendor   = ven ? ven : "";

    c.gl_major = geti(GL_MAJOR_VERSION);
    c.gl_minor = geti(GL_MINOR_VERSION);
    int maj = 4, min = 5;
    if (sl && std::sscanf(sl, "%d.%d", &maj, &min) == 2)
        c.glsl_version = maj * 100 + min;
    else
        c.glsl_version = 450;

    // Расширения
    std::unordered_set<std::string> ext;
    const GLint n_ext = geti(GL_NUM_EXTENSIONS);
    for (GLint i = 0; i < n_ext; ++i) {
        const char* e = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
        if (e) ext.insert(e);
    }
    auto has = [&](const char* name) { return ext.count(name) != 0; };

    c.s3tc = has("GL_EXT_texture_compression_s3tc");
    c.rgtc = true; // core с OpenGL 3.0
    c.bptc = has("GL_ARB_texture_compression_bptc") || (c.gl_major > 4 || (c.gl_major == 4 && c.gl_minor >= 2));
    c.anisotropy = has("GL_EXT_texture_filter_anisotropic") || has("GL_ARB_texture_filter_anisotropic");
    c.fp64 = has("GL_ARB_gpu_shader_fp64");
    c.int64 = has("GL_ARB_gpu_shader_int64");
    c.polygon_offset_clamp = has("GL_ARB_polygon_offset_clamp") || has("GL_EXT_polygon_offset_clamp");
    c.shader_viewport_layer = has("GL_ARB_shader_viewport_layer_array");
    c.depth_bounds = has("GL_EXT_depth_bounds_test");
    c.image_load_formatted = has("GL_EXT_shader_image_load_formatted");
    c.texture_cube_array = true;
    if (c.anisotropy) c.max_anisotropy = getf(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT);

    c.max_texture_size = geti(GL_MAX_TEXTURE_SIZE);
    c.max_3d_size = geti(GL_MAX_3D_TEXTURE_SIZE);
    c.max_cube_size = geti(GL_MAX_CUBE_MAP_TEXTURE_SIZE);
    c.max_array_layers = geti(GL_MAX_ARRAY_TEXTURE_LAYERS);
    c.max_ubo_size = geti(GL_MAX_UNIFORM_BLOCK_SIZE);
    c.max_ssbo_size = geti(GL_MAX_SHADER_STORAGE_BLOCK_SIZE);
    c.max_ubo_bindings = geti(GL_MAX_UNIFORM_BUFFER_BINDINGS);
    c.max_ssbo_bindings = geti(GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS);
    c.max_combined_tex_units = geti(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS);
    c.max_image_units = geti(GL_MAX_IMAGE_UNITS);
    c.max_draw_buffers = std::min(geti(GL_MAX_DRAW_BUFFERS), geti(GL_MAX_COLOR_ATTACHMENTS));
    c.max_viewports = geti(GL_MAX_VIEWPORTS);
    c.ubo_align = std::max(geti(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT), 16);
    c.ssbo_align = std::max(geti(GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT), 16);
    c.tbo_align = std::max(geti(GL_TEXTURE_BUFFER_OFFSET_ALIGNMENT), 16);
    c.max_texture_buffer_size = geti(GL_MAX_TEXTURE_BUFFER_SIZE);
    c.max_vertex_attribs = geti(GL_MAX_VERTEX_ATTRIBS);
    c.max_vertex_bindings = geti(GL_MAX_VERTEX_ATTRIB_BINDINGS);
    c.max_vertex_attrib_stride = geti(GL_MAX_VERTEX_ATTRIB_STRIDE);
    c.max_vertex_ssbos = geti(GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS);
    c.max_fragment_ssbos = geti(GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS);
    c.max_geometry_ssbos = geti(GL_MAX_GEOMETRY_SHADER_STORAGE_BLOCKS);
    c.max_tess_ctrl_ssbos = geti(GL_MAX_TESS_CONTROL_SHADER_STORAGE_BLOCKS);
    c.max_tess_eval_ssbos = geti(GL_MAX_TESS_EVALUATION_SHADER_STORAGE_BLOCKS);
    c.max_compute_ssbos = geti(GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS);
    c.max_combined_ssbos = geti(GL_MAX_COMBINED_SHADER_STORAGE_BLOCKS);
    vogl_log_info("Лимиты SSBO: MAX_VERTEX_SHADER_STORAGE_BLOCKS=%d MAX_FRAGMENT_SHADER_STORAGE_BLOCKS=%d "
                  "MAX_GEOMETRY_SHADER_STORAGE_BLOCKS=%d MAX_TESS_CONTROL_SHADER_STORAGE_BLOCKS=%d "
                  "MAX_TESS_EVALUATION_SHADER_STORAGE_BLOCKS=%d MAX_COMPUTE_SHADER_STORAGE_BLOCKS=%d "
                  "MAX_COMBINED_SHADER_STORAGE_BLOCKS=%d MAX_SHADER_STORAGE_BUFFER_BINDINGS=%d "
                  "MAX_SHADER_STORAGE_BLOCK_SIZE=%d SSBO_ALIGN=%d UBO_ALIGN=%d",
                  c.max_vertex_ssbos, c.max_fragment_ssbos, c.max_geometry_ssbos, c.max_tess_ctrl_ssbos,
                  c.max_tess_eval_ssbos, c.max_compute_ssbos, c.max_combined_ssbos, c.max_ssbo_bindings,
                  c.max_ssbo_size, c.ssbo_align, c.ubo_align);
    c.color_samples_mask = sample_mask_for(GL_RGBA8);
    c.depth_samples_mask = sample_mask_for(GL_DEPTH24_STENCIL8) & c.color_samples_mask;
    if (c.depth_samples_mask == 0) c.depth_samples_mask = 1;

    // ── Свойства ──────────────────────────────────────────────────────
    VkPhysicalDeviceProperties& p = phys->properties;
    p = {};
    p.apiVersion = VOGL_API_VERSION;
    p.driverVersion = VOGL_DRIVER_VERSION;
    const bool intel = phys->gl_vendor.find("Intel") != std::string::npos ||
                       phys->gl_renderer.find("Intel") != std::string::npos;
    p.vendorID = intel ? 0x8086u : 0x10005u;   // 0x10005 = Mesa
    p.deviceID = (intel && phys->gl_renderer.find("4600") != std::string::npos) ? 0x0416u : 0u;
    p.deviceType = VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
    std::snprintf(p.deviceName, sizeof(p.deviceName), "%.200s (VOGL)",
                  phys->gl_renderer.empty() ? "OpenGL device" : phys->gl_renderer.c_str());
    // pipelineCacheUUID — хэш строки версии GL (кэш у нас не сериализуется).
    {
        uint64_t h = 1469598103934665603ull;
        for (char ch : phys->gl_version + phys->gl_renderer) { h ^= static_cast<uint8_t>(ch); h *= 1099511628211ull; }
        std::memcpy(p.pipelineCacheUUID, &h, 8);
        const uint64_t tag = 0x564f474c32303030ull; // "VOGL2000"
        std::memcpy(p.pipelineCacheUUID + 8, &tag, 8);
    }

    VkPhysicalDeviceLimits& L = p.limits;
    L.maxImageDimension1D = c.max_texture_size;
    L.maxImageDimension2D = c.max_texture_size;
    L.maxImageDimension3D = c.max_3d_size;
    L.maxImageDimensionCube = c.max_cube_size;
    L.maxImageArrayLayers = c.max_array_layers;
    L.maxTexelBufferElements = static_cast<uint32_t>(c.max_texture_buffer_size);
    L.maxUniformBufferRange = static_cast<uint32_t>(c.max_ubo_size);
    L.maxStorageBufferRange = static_cast<uint32_t>(std::min<int64_t>(c.max_ssbo_size, 0x7FFFFFFF));
    L.maxPushConstantsSize = 256;
    L.maxMemoryAllocationCount = 4096;
    L.maxSamplerAllocationCount = 4000;
    L.bufferImageGranularity = 1;
    L.sparseAddressSpaceSize = 0;
    L.maxBoundDescriptorSets = 8;
    L.maxPerStageDescriptorSamplers = std::min<uint32_t>(c.max_combined_tex_units, 64);
    L.maxPerStageDescriptorUniformBuffers = std::min<uint32_t>(c.max_ubo_bindings, 24);
    L.maxPerStageDescriptorStorageBuffers = std::min<uint32_t>(c.max_ssbo_bindings, 24);
    L.maxPerStageDescriptorSampledImages = std::min<uint32_t>(c.max_combined_tex_units, 64);
    L.maxPerStageDescriptorStorageImages = std::min<uint32_t>(c.max_image_units, 8);
    L.maxPerStageDescriptorInputAttachments = 0;
    L.maxPerStageResources = 128;
    L.maxDescriptorSetSamplers = L.maxPerStageDescriptorSamplers * 4;
    L.maxDescriptorSetUniformBuffers = L.maxPerStageDescriptorUniformBuffers * 4;
    L.maxDescriptorSetUniformBuffersDynamic = 8;
    L.maxDescriptorSetStorageBuffers = L.maxPerStageDescriptorStorageBuffers * 4;
    L.maxDescriptorSetStorageBuffersDynamic = 4;
    L.maxDescriptorSetSampledImages = L.maxPerStageDescriptorSampledImages * 4;
    L.maxDescriptorSetStorageImages = L.maxPerStageDescriptorStorageImages * 4;
    L.maxDescriptorSetInputAttachments = 0;
    L.maxVertexInputAttributes = std::min(c.max_vertex_attribs, 32);
    L.maxVertexInputBindings = std::min(c.max_vertex_bindings, 32);
    L.maxVertexInputAttributeOffset = 2047;
    L.maxVertexInputBindingStride = std::min(c.max_vertex_attrib_stride, 2048);
    L.maxVertexOutputComponents = geti(GL_MAX_VERTEX_OUTPUT_COMPONENTS);
    L.maxTessellationGenerationLevel = geti(GL_MAX_TESS_GEN_LEVEL);
    L.maxTessellationPatchSize = geti(GL_MAX_PATCH_VERTICES);
    L.maxTessellationControlPerVertexInputComponents = geti(GL_MAX_TESS_CONTROL_INPUT_COMPONENTS);
    L.maxTessellationControlPerVertexOutputComponents = geti(GL_MAX_TESS_CONTROL_OUTPUT_COMPONENTS);
    L.maxTessellationControlPerPatchOutputComponents = geti(GL_MAX_TESS_PATCH_COMPONENTS);
    L.maxTessellationControlTotalOutputComponents = geti(GL_MAX_TESS_CONTROL_TOTAL_OUTPUT_COMPONENTS);
    L.maxTessellationEvaluationInputComponents = geti(GL_MAX_TESS_EVALUATION_INPUT_COMPONENTS);
    L.maxTessellationEvaluationOutputComponents = geti(GL_MAX_TESS_EVALUATION_OUTPUT_COMPONENTS);
    L.maxGeometryShaderInvocations = geti(GL_MAX_GEOMETRY_SHADER_INVOCATIONS);
    L.maxGeometryInputComponents = geti(GL_MAX_GEOMETRY_INPUT_COMPONENTS);
    L.maxGeometryOutputComponents = geti(GL_MAX_GEOMETRY_OUTPUT_COMPONENTS);
    L.maxGeometryOutputVertices = geti(GL_MAX_GEOMETRY_OUTPUT_VERTICES);
    L.maxGeometryTotalOutputComponents = geti(GL_MAX_GEOMETRY_TOTAL_OUTPUT_COMPONENTS);
    L.maxFragmentInputComponents = geti(GL_MAX_FRAGMENT_INPUT_COMPONENTS);
    L.maxFragmentOutputAttachments = c.max_draw_buffers;
    L.maxFragmentDualSrcAttachments = std::max(geti(GL_MAX_DUAL_SOURCE_DRAW_BUFFERS), 1);
    L.maxFragmentCombinedOutputResources = 16;
    L.maxComputeSharedMemorySize = geti(GL_MAX_COMPUTE_SHARED_MEMORY_SIZE);
    for (GLuint i = 0; i < 3; ++i) {
        L.maxComputeWorkGroupCount[i] = static_cast<uint32_t>(getii(GL_MAX_COMPUTE_WORK_GROUP_COUNT, i));
        L.maxComputeWorkGroupSize[i] = static_cast<uint32_t>(getii(GL_MAX_COMPUTE_WORK_GROUP_SIZE, i));
    }
    L.maxComputeWorkGroupInvocations = geti(GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS);
    L.subPixelPrecisionBits = 8;
    L.subTexelPrecisionBits = 8;
    L.mipmapPrecisionBits = 8;
    L.maxDrawIndexedIndexValue = 0xFFFFFFFFu;
    L.maxDrawIndirectCount = 0x7FFFFFFFu;
    L.maxSamplerLodBias = getf(GL_MAX_TEXTURE_LOD_BIAS);
    L.maxSamplerAnisotropy = c.anisotropy ? c.max_anisotropy : 1.0f;
    L.maxViewports = static_cast<uint32_t>(c.max_viewports);
    GLint vd[2] = {16384, 16384};
    glGetIntegerv(GL_MAX_VIEWPORT_DIMS, vd);
    L.maxViewportDimensions[0] = static_cast<uint32_t>(vd[0]);
    L.maxViewportDimensions[1] = static_cast<uint32_t>(vd[1]);
    GLfloat vb[2] = {-32768.0f, 32768.0f};
    glGetFloatv(GL_VIEWPORT_BOUNDS_RANGE, vb);
    L.viewportBoundsRange[0] = vb[0];
    L.viewportBoundsRange[1] = vb[1];
    L.viewportSubPixelBits = static_cast<uint32_t>(std::max(geti(GL_VIEWPORT_SUBPIXEL_BITS), 0));
    L.minMemoryMapAlignment = 4096;
    L.minTexelBufferOffsetAlignment = static_cast<VkDeviceSize>(c.tbo_align);
    L.minUniformBufferOffsetAlignment = static_cast<VkDeviceSize>(c.ubo_align);
    L.minStorageBufferOffsetAlignment = static_cast<VkDeviceSize>(c.ssbo_align);
    L.minTexelOffset = geti(GL_MIN_PROGRAM_TEXEL_OFFSET);
    L.maxTexelOffset = static_cast<uint32_t>(geti(GL_MAX_PROGRAM_TEXEL_OFFSET));
    L.minTexelGatherOffset = geti(GL_MIN_PROGRAM_TEXTURE_GATHER_OFFSET);
    L.maxTexelGatherOffset = static_cast<uint32_t>(geti(GL_MAX_PROGRAM_TEXTURE_GATHER_OFFSET));
    L.minInterpolationOffset = -0.5f;
    L.maxInterpolationOffset = 0.5f;
    L.subPixelInterpolationOffsetBits = 4;
    L.maxFramebufferWidth = static_cast<uint32_t>(geti(GL_MAX_FRAMEBUFFER_WIDTH));
    L.maxFramebufferHeight = static_cast<uint32_t>(geti(GL_MAX_FRAMEBUFFER_HEIGHT));
    L.maxFramebufferLayers = static_cast<uint32_t>(geti(GL_MAX_FRAMEBUFFER_LAYERS));
    L.framebufferColorSampleCounts = c.color_samples_mask;
    L.framebufferDepthSampleCounts = c.depth_samples_mask;
    L.framebufferStencilSampleCounts = c.depth_samples_mask;
    L.framebufferNoAttachmentsSampleCounts = c.color_samples_mask;
    L.maxColorAttachments = static_cast<uint32_t>(c.max_draw_buffers);
    L.sampledImageColorSampleCounts = c.color_samples_mask;
    L.sampledImageIntegerSampleCounts = 1;
    L.sampledImageDepthSampleCounts = c.depth_samples_mask;
    L.sampledImageStencilSampleCounts = c.depth_samples_mask;
    L.storageImageSampleCounts = VK_SAMPLE_COUNT_1_BIT;
    L.maxSampleMaskWords = 1;
    L.timestampComputeAndGraphics = VK_TRUE;
    L.timestampPeriod = 1.0f; // GL_TIMESTAMP измеряется в наносекундах
    L.maxClipDistances = static_cast<uint32_t>(geti(GL_MAX_CLIP_DISTANCES));
    L.maxCullDistances = static_cast<uint32_t>(std::max(geti(GL_MAX_CULL_DISTANCES), 0));
    L.maxCombinedClipAndCullDistances = static_cast<uint32_t>(geti(GL_MAX_COMBINED_CLIP_AND_CULL_DISTANCES));
    L.discreteQueuePriorities = 2;
    GLfloat ps[2] = {1.0f, 64.0f};
    glGetFloatv(GL_POINT_SIZE_RANGE, ps);
    L.pointSizeRange[0] = ps[0];
    L.pointSizeRange[1] = ps[1];
    L.lineWidthRange[0] = 1.0f;
    L.lineWidthRange[1] = 1.0f;
    L.pointSizeGranularity = 0.125f;
    L.lineWidthGranularity = 0.0f;
    L.strictLines = VK_FALSE;
    L.standardSampleLocations = VK_TRUE;
    L.optimalBufferCopyOffsetAlignment = 4;
    L.optimalBufferCopyRowPitchAlignment = 4;
    L.nonCoherentAtomSize = 64;

    // ── Фичи ──────────────────────────────────────────────────────────
    VkPhysicalDeviceFeatures& f = phys->features;
    f = {};
    // Многие приложения запрашивают robustBufferAccess «на всякий случай»; выход за
    // границы буфера в GL и так не приводит к аварии драйвера, поэтому заявляем её.
    f.robustBufferAccess = VK_TRUE;
    f.fullDrawIndexUint32 = VK_TRUE;
    f.imageCubeArray = VK_TRUE;
    f.independentBlend = VK_TRUE;
    f.geometryShader = VK_TRUE;
    f.tessellationShader = VK_TRUE;
    f.sampleRateShading = VK_TRUE;
    f.dualSrcBlend = VK_TRUE;
    f.logicOp = VK_TRUE;
    f.multiDrawIndirect = VK_TRUE;
    f.drawIndirectFirstInstance = VK_TRUE;
    f.depthClamp = VK_TRUE;
    f.depthBiasClamp = c.polygon_offset_clamp ? VK_TRUE : VK_FALSE;
    f.fillModeNonSolid = VK_TRUE;
    f.depthBounds = VK_FALSE;
    f.wideLines = VK_FALSE;
    f.largePoints = VK_TRUE;
    f.alphaToOne = VK_TRUE;
    f.multiViewport = VK_TRUE;
    f.samplerAnisotropy = c.anisotropy ? VK_TRUE : VK_FALSE;
    f.textureCompressionBC = (c.s3tc && c.rgtc && c.bptc) ? VK_TRUE : VK_FALSE;
    f.occlusionQueryPrecise = VK_TRUE;
    f.vertexPipelineStoresAndAtomics = c.max_vertex_ssbos > 0 ? VK_TRUE : VK_FALSE;
    f.fragmentStoresAndAtomics = c.max_fragment_ssbos > 0 ? VK_TRUE : VK_FALSE;
    f.shaderImageGatherExtended = VK_TRUE;
    f.shaderStorageImageExtendedFormats = VK_TRUE;
    f.shaderStorageImageReadWithoutFormat = c.image_load_formatted ? VK_TRUE : VK_FALSE;
    f.shaderStorageImageWriteWithoutFormat = c.image_load_formatted ? VK_TRUE : VK_FALSE;
    f.shaderUniformBufferArrayDynamicIndexing = VK_TRUE;
    f.shaderSampledImageArrayDynamicIndexing = VK_TRUE;
    f.shaderStorageBufferArrayDynamicIndexing = VK_TRUE;
    f.shaderStorageImageArrayDynamicIndexing = VK_TRUE;
    f.shaderClipDistance = VK_TRUE;
    f.shaderCullDistance = L.maxCullDistances > 0 ? VK_TRUE : VK_FALSE;
    f.shaderFloat64 = c.fp64 ? VK_TRUE : VK_FALSE;
    f.shaderInt64 = c.int64 ? VK_TRUE : VK_FALSE;

    // ── Память ────────────────────────────────────────────────────────
    const long page_size = sysconf(_SC_PAGESIZE);
    const long pages = sysconf(_SC_PHYS_PAGES);
    VkDeviceSize ram = (page_size > 0 && pages > 0)
        ? static_cast<VkDeviceSize>(page_size) * static_cast<VkDeviceSize>(pages)
        : (4ull << 30);
    VkPhysicalDeviceMemoryProperties& m = phys->memory;
    m = {};
    m.memoryHeapCount = 2;
    m.memoryHeaps[0].size = ram / 4 * 3;
    m.memoryHeaps[0].flags = VK_MEMORY_HEAP_DEVICE_LOCAL_BIT;
    m.memoryHeaps[1].size = ram / 2;
    m.memoryHeaps[1].flags = 0;
    m.memoryTypeCount = 4;
    m.memoryTypes[0] = {VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0};
    m.memoryTypes[1] = {VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 1};
    m.memoryTypes[2] = {VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT |
                        VK_MEMORY_PROPERTY_HOST_CACHED_BIT, 1};
    m.memoryTypes[3] = {VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0};

    // ── Очереди ───────────────────────────────────────────────────────
    phys->queue_family.queueFlags = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT;
    phys->queue_family.queueCount = 4;
    phys->queue_family.timestampValidBits = 64;
    phys->queue_family.minImageTransferGranularity = {1, 1, 1};

    vogl_gl_check("physical_device_query_gl");
    phys->probed = true;
}

// ─────────────────────────────────────────────────────────────────────────────
// Entry points
// ─────────────────────────────────────────────────────────────────────────────

static VoglPhysicalDevice* phys_of(VkPhysicalDevice d) { return vogl_from<VoglPhysicalDevice>(d); }

VkResult VKAPI_CALL vogl_EnumeratePhysicalDevices(
    VkInstance instance, uint32_t* pCount, VkPhysicalDevice* pDevices)
{
    vogl_log_call(__func__);
    if (!instance || !pCount) return VK_ERROR_INITIALIZATION_FAILED;
    auto* inst = vogl_from<VoglInstance>(instance);
    const uint32_t n = static_cast<uint32_t>(inst->physical_devices.size());
    if (!pDevices) { *pCount = n; return VK_SUCCESS; }
    const uint32_t copy = std::min(*pCount, n);
    for (uint32_t i = 0; i < copy; ++i)
        pDevices[i] = vogl_to<VkPhysicalDevice>(inst->physical_devices[i]);
    *pCount = copy;
    return copy < n ? VK_INCOMPLETE : VK_SUCCESS;
}

void VKAPI_CALL vogl_GetPhysicalDeviceProperties(VkPhysicalDevice d, VkPhysicalDeviceProperties* p) {
    vogl_log_call(__func__);
    if (d && p) *p = phys_of(d)->properties;
}

void VKAPI_CALL vogl_GetPhysicalDeviceFeatures(VkPhysicalDevice d, VkPhysicalDeviceFeatures* f) {
    vogl_log_call(__func__);
    if (d && f) *f = phys_of(d)->features;
}

void VKAPI_CALL vogl_GetPhysicalDeviceQueueFamilyProperties(
    VkPhysicalDevice d, uint32_t* pCount, VkQueueFamilyProperties* p)
{
    vogl_log_call(__func__);
    if (!d || !pCount) return;
    if (!p) { *pCount = 1; return; }
    if (*pCount >= 1) { p[0] = phys_of(d)->queue_family; *pCount = 1; }
    else *pCount = 0;
}

void VKAPI_CALL vogl_GetPhysicalDeviceMemoryProperties(
    VkPhysicalDevice d, VkPhysicalDeviceMemoryProperties* p)
{
    vogl_log_call(__func__);
    if (d && p) *p = phys_of(d)->memory;
}

void VKAPI_CALL vogl_GetPhysicalDeviceFormatProperties(
    VkPhysicalDevice d, VkFormat format, VkFormatProperties* p)
{
    vogl_log_call(__func__);
    if (d && p) *p = vogl_format_properties(phys_of(d), format);
}

static VkResult image_format_properties(
    VoglPhysicalDevice* phys, VkFormat format, VkImageType type, VkImageTiling tiling,
    VkImageUsageFlags usage, VkImageCreateFlags flags, VkImageFormatProperties* out)
{
    *out = {};
    if (tiling != VK_IMAGE_TILING_OPTIMAL) return VK_ERROR_FORMAT_NOT_SUPPORTED;
    const VkFormatProperties fp = vogl_format_properties(phys, format);
    const VkFormatFeatureFlags feat = fp.optimalTilingFeatures;
    if (!feat) return VK_ERROR_FORMAT_NOT_SUPPORTED;

    if ((usage & VK_IMAGE_USAGE_SAMPLED_BIT) && !(feat & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT))
        return VK_ERROR_FORMAT_NOT_SUPPORTED;
    if ((usage & VK_IMAGE_USAGE_STORAGE_BIT) && !(feat & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT))
        return VK_ERROR_FORMAT_NOT_SUPPORTED;
    if ((usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) && !(feat & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT))
        return VK_ERROR_FORMAT_NOT_SUPPORTED;
    if ((usage & VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) && !(feat & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT))
        return VK_ERROR_FORMAT_NOT_SUPPORTED;
    if ((flags & VK_IMAGE_CREATE_SPARSE_BINDING_BIT) || (flags & VK_IMAGE_CREATE_SPARSE_RESIDENCY_BIT) ||
        (flags & VK_IMAGE_CREATE_SPARSE_ALIASED_BIT))
        return VK_ERROR_FORMAT_NOT_SUPPORTED;
    if ((flags & VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT) && type != VK_IMAGE_TYPE_2D)
        return VK_ERROR_FORMAT_NOT_SUPPORTED;

    const VoglGLCaps& c = phys->caps;
    switch (type) {
    case VK_IMAGE_TYPE_1D:
        out->maxExtent = {static_cast<uint32_t>(c.max_texture_size), 1, 1};
        out->maxArrayLayers = c.max_array_layers;
        break;
    case VK_IMAGE_TYPE_2D:
        out->maxExtent = {static_cast<uint32_t>(c.max_texture_size), static_cast<uint32_t>(c.max_texture_size), 1};
        out->maxArrayLayers = c.max_array_layers;
        break;
    case VK_IMAGE_TYPE_3D:
        out->maxExtent = {static_cast<uint32_t>(c.max_3d_size), static_cast<uint32_t>(c.max_3d_size),
                          static_cast<uint32_t>(c.max_3d_size)};
        out->maxArrayLayers = 1;
        break;
    default:
        return VK_ERROR_FORMAT_NOT_SUPPORTED;
    }
    uint32_t maxdim = std::max({out->maxExtent.width, out->maxExtent.height, out->maxExtent.depth});
    uint32_t levels = 1;
    while (maxdim > 1) { maxdim >>= 1; ++levels; }
    out->maxMipLevels = levels;

    out->sampleCounts = VK_SAMPLE_COUNT_1_BIT;
    if (type == VK_IMAGE_TYPE_2D && !(flags & VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT) &&
        !(usage & VK_IMAGE_USAGE_STORAGE_BIT)) {
        const VoglFormatInfo* fi = vogl_format_info(format);
        if (fi && !(fi->flags & FMT_COMPRESSED)) {
            out->sampleCounts = (fi->flags & (FMT_DEPTH | FMT_STENCIL))
                ? phys->caps.depth_samples_mask
                : ((fi->flags & FMT_INT) ? 1u : phys->caps.color_samples_mask);
        }
    }
    out->maxResourceSize = 1ull << 31;
    return VK_SUCCESS;
}

VkResult VKAPI_CALL vogl_GetPhysicalDeviceImageFormatProperties(
    VkPhysicalDevice d, VkFormat format, VkImageType type, VkImageTiling tiling,
    VkImageUsageFlags usage, VkImageCreateFlags flags, VkImageFormatProperties* p)
{
    vogl_log_call(__func__);
    if (!d || !p) return VK_ERROR_INITIALIZATION_FAILED;
    return image_format_properties(phys_of(d), format, type, tiling, usage, flags, p);
}

void VKAPI_CALL vogl_GetPhysicalDeviceSparseImageFormatProperties(
    VkPhysicalDevice, VkFormat, VkImageType, VkSampleCountFlagBits, VkImageUsageFlags,
    VkImageTiling, uint32_t* pCount, VkSparseImageFormatProperties*)
{
    vogl_log_call(__func__);
    if (pCount) *pCount = 0;
}

// ── VK_KHR_get_physical_device_properties2 ──────────────────────────────
// KHR-имена совпадают по типам с функциями ядра 1.1 и делегируют им
// (реализация с обработкой pNext-цепочек — в vulkan11.cpp).

VOGL_DECL(GetPhysicalDeviceProperties2);
VOGL_DECL(GetPhysicalDeviceFeatures2);
VOGL_DECL(GetPhysicalDeviceFormatProperties2);
VOGL_DECL(GetPhysicalDeviceImageFormatProperties2);
VOGL_DECL(GetPhysicalDeviceQueueFamilyProperties2);
VOGL_DECL(GetPhysicalDeviceMemoryProperties2);
VOGL_DECL(GetPhysicalDeviceSparseImageFormatProperties2);

void VKAPI_CALL vogl_GetPhysicalDeviceProperties2KHR(VkPhysicalDevice d, VkPhysicalDeviceProperties2KHR* p) {
    vogl_GetPhysicalDeviceProperties2(d, p);
}

void VKAPI_CALL vogl_GetPhysicalDeviceFeatures2KHR(VkPhysicalDevice d, VkPhysicalDeviceFeatures2KHR* p) {
    vogl_GetPhysicalDeviceFeatures2(d, p);
}

void VKAPI_CALL vogl_GetPhysicalDeviceFormatProperties2KHR(
    VkPhysicalDevice d, VkFormat format, VkFormatProperties2KHR* p)
{
    vogl_GetPhysicalDeviceFormatProperties2(d, format, p);
}

VkResult VKAPI_CALL vogl_GetPhysicalDeviceImageFormatProperties2KHR(
    VkPhysicalDevice d, const VkPhysicalDeviceImageFormatInfo2KHR* info,
    VkImageFormatProperties2KHR* p)
{
    return vogl_GetPhysicalDeviceImageFormatProperties2(d, info, p);
}

void VKAPI_CALL vogl_GetPhysicalDeviceQueueFamilyProperties2KHR(
    VkPhysicalDevice d, uint32_t* pCount, VkQueueFamilyProperties2KHR* p)
{
    vogl_GetPhysicalDeviceQueueFamilyProperties2(d, pCount, p);
}

void VKAPI_CALL vogl_GetPhysicalDeviceMemoryProperties2KHR(
    VkPhysicalDevice d, VkPhysicalDeviceMemoryProperties2KHR* p)
{
    vogl_GetPhysicalDeviceMemoryProperties2(d, p);
}

void VKAPI_CALL vogl_GetPhysicalDeviceSparseImageFormatProperties2KHR(
    VkPhysicalDevice d, const VkPhysicalDeviceSparseImageFormatInfo2KHR* info,
    uint32_t* pCount, VkSparseImageFormatProperties2KHR* p)
{
    vogl_GetPhysicalDeviceSparseImageFormatProperties2(d, info, pCount, p);
}

// ── Расширения / слои ───────────────────────────────────────────────────

static VkResult fill_ext(const std::vector<VkExtensionProperties>& src,
                         uint32_t* pCount, VkExtensionProperties* p)
{
    if (!p) { *pCount = static_cast<uint32_t>(src.size()); return VK_SUCCESS; }
    const uint32_t copy = std::min<uint32_t>(*pCount, static_cast<uint32_t>(src.size()));
    for (uint32_t i = 0; i < copy; ++i) p[i] = src[i];
    *pCount = copy;
    return copy < src.size() ? VK_INCOMPLETE : VK_SUCCESS;
}

VkResult VKAPI_CALL vogl_EnumerateInstanceExtensionProperties(
    const char* layer, uint32_t* pCount, VkExtensionProperties* p)
{
    vogl_log_call(__func__);
    if (!pCount) return VK_ERROR_INITIALIZATION_FAILED;
    if (layer) return VK_ERROR_LAYER_NOT_PRESENT;
    const std::vector<VkExtensionProperties>& exts = vogl_instance_extension_list();
    return fill_ext(exts, pCount, p);
}

VkResult VKAPI_CALL vogl_EnumerateDeviceExtensionProperties(
    VkPhysicalDevice d, const char* layer, uint32_t* pCount, VkExtensionProperties* p)
{
    vogl_log_call(__func__);
    if (!d || !pCount) return VK_ERROR_INITIALIZATION_FAILED;
    if (layer) return VK_ERROR_LAYER_NOT_PRESENT;
    const std::vector<VkExtensionProperties>& exts = vogl_device_extension_list();
    return fill_ext(exts, pCount, p);
}

VkResult VKAPI_CALL vogl_EnumerateInstanceLayerProperties(uint32_t* pCount, VkLayerProperties*) {
    vogl_log_call(__func__);
    if (!pCount) return VK_ERROR_INITIALIZATION_FAILED;
    *pCount = 0;
    return VK_SUCCESS;
}

VkResult VKAPI_CALL vogl_EnumerateDeviceLayerProperties(VkPhysicalDevice, uint32_t* pCount, VkLayerProperties*) {
    vogl_log_call(__func__);
    if (!pCount) return VK_ERROR_INITIALIZATION_FAILED;
    *pCount = 0;
    return VK_SUCCESS;
}

VkResult VKAPI_CALL vogl_EnumerateInstanceVersion(uint32_t* pVersion) {
    vogl_log_call(__func__);
    if (!pVersion) return VK_ERROR_INITIALIZATION_FAILED;
    *pVersion = VOGL_API_VERSION;
    return VK_SUCCESS;
}
