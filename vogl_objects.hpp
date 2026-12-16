#pragma once

// ─────────────────────────────────────────────────────────────────────────────
// vogl_objects.hpp — определения всех объектов VOGL.
//
// Архитектура v0.2:
//   * handle любого объекта == адрес его структуры (reinterpret_cast);
//   * VkDeviceMemory == один GL buffer object (glBufferStorage); host-visible
//     память постоянно отображена (persistent + coherent mapping), поэтому
//     vkMapMemory возвращает указатель на НАСТОЯЩУЮ память, которую видит GL;
//   * VkBuffer == (память, смещение, размер): GL-команды работают с буфером
//     памяти напрямую через glBindBufferRange / glCopyNamedBufferSubData;
//   * VkImage == GL texture (glTextureStorage*), создаётся при BindImageMemory;
//   * VkCommandBuffer записывает std::variant-команды, исполняемые при
//     vkQueueSubmit под одним GL-контекстом;
//   * весь доступ к GL идёт под VoglGLScope (мьютекс + привязка контекста).
// ─────────────────────────────────────────────────────────────────────────────

#include "vogl_common.hpp"

struct VoglInstance;
struct VoglPhysicalDevice;
struct VoglDevice;
struct VoglQueue;
struct VoglMemory;
struct VoglBuffer;
struct VoglBufferView;
struct VoglImage;
struct VoglImageView;
struct VoglSampler;
struct VoglShaderModule;
struct VoglPipelineLayout;
struct VoglPipeline;
struct VoglDescriptorSetLayout;
struct VoglDescriptorPool;
struct VoglDescriptorSet;
struct VoglRenderPass;
struct VoglFramebuffer;
struct VoglCommandPool;
struct VoglCommandBuffer;
struct VoglFence;
struct VoglSemaphore;
struct VoglEvent;
struct VoglQueryPool;
struct VoglSwapchain;
struct VoglFormatInfo;

// ─────────────────────────────────────────────────────────────────────────────
// Возможности OpenGL, заполняются при пробинге (gl_context.cpp)
// ─────────────────────────────────────────────────────────────────────────────

struct VoglGLCaps {
    int gl_major = 0;
    int gl_minor = 0;
    int glsl_version = 0;        // 450, 460, ...

    bool s3tc = false;           // EXT_texture_compression_s3tc (+sRGB)
    bool rgtc = false;           // RGTC (BC4/BC5)
    bool bptc = false;           // BPTC (BC6H/BC7)
    bool anisotropy = false;
    bool fp64 = false;
    bool int64 = false;
    bool polygon_offset_clamp = false;
    bool shader_viewport_layer = false;
    bool depth_bounds = false;
    bool image_load_formatted = false;
    bool texture_cube_array = false;

    float max_anisotropy = 1.0f;

    GLint max_texture_size = 0;
    GLint max_3d_size = 0;
    GLint max_cube_size = 0;
    GLint max_array_layers = 0;
    GLint max_ubo_size = 0;
    GLint max_ssbo_size = 0;
    GLint max_ubo_bindings = 0;
    GLint max_ssbo_bindings = 0;
    GLint max_combined_tex_units = 0;
    GLint max_image_units = 0;
    GLint max_draw_buffers = 0;
    GLint max_viewports = 1;
    GLint ubo_align = 256;
    GLint ssbo_align = 256;
    GLint tbo_align = 256;
    GLint max_texture_buffer_size = 0;
    GLint max_vertex_attribs = 16;
    GLint max_vertex_bindings = 16;
    GLint max_vertex_attrib_stride = 2048;
    GLint max_vertex_ssbos = 0;
    GLint max_fragment_ssbos = 0;
    GLint max_geometry_ssbos = 0;
    GLint max_tess_ctrl_ssbos = 0;
    GLint max_tess_eval_ssbos = 0;
    GLint max_compute_ssbos = 0;
    GLint max_combined_ssbos = 0;

    uint32_t color_samples_mask = 1;   // VkSampleCountFlags
    uint32_t depth_samples_mask = 1;
};

// ─────────────────────────────────────────────────────────────────────────────
// Instance / PhysicalDevice / Device / Queue
// ─────────────────────────────────────────────────────────────────────────────

struct VoglInstance {
    VK_LOADER_DATA loader_data{};
    Display* dpy = nullptr;             // для GLX (используется под GL-мьютексом устройства)
    bool owns_dpy = false;
    Display* qdpy = nullptr;            // отдельное соединение для запросов к окнам
    std::mutex q_mutex;                 // сериализует вызовы Xlib на qdpy
    std::mutex surf_mutex;              // защищает surfaces
    std::unordered_set<const void*> surfaces;   // VkSurfaceKHR, созданные ICD (vkCreateXlibSurfaceKHR)
    std::vector<VoglPhysicalDevice*> physical_devices;
    bool ext_surface = false;
    bool ext_xlib = false;
    bool ext_xcb = false;
    bool ext_props2 = false;
    uint32_t api_version = VK_API_VERSION_1_0;
};

struct VoglPhysicalDevice {
    VK_LOADER_DATA loader_data{};
    VoglInstance* instance = nullptr;

    VkPhysicalDeviceProperties properties{};
    VkPhysicalDeviceFeatures features{};
    VkPhysicalDeviceMemoryProperties memory{};
    VkQueueFamilyProperties queue_family{};

    VoglGLCaps caps;
    std::string gl_version;
    std::string gl_renderer;
    std::string gl_vendor;
    bool probed = false;
};

struct VoglQueue {
    VK_LOADER_DATA loader_data{};
    VoglDevice* device = nullptr;
    uint32_t family = 0;
    uint32_t index = 0;
};

struct VoglDevice {
    VK_LOADER_DATA loader_data{};
    VoglPhysicalDevice* physical = nullptr;
    VkPhysicalDeviceFeatures enabled_features{};
    bool ext_swapchain = false;
    std::vector<VoglQueue*> queues;

    // ── GL ──────────────────────────────────────────────────────────────
    GLXFBConfig fb_config = nullptr;
    GLXContext  ctx = nullptr;
    GLXPbuffer  pbuf = 0;

    std::recursive_mutex gl_mutex;
    std::atomic<int> gl_waiters{0};
    int  gl_depth = 0;                 // защищено gl_mutex
    bool gl_sticky = false;            // не отпускать контекст между вызовами
    // сохранённый предыдущий контекст потока (на время gl_depth > 0)
    GLXContext   prev_ctx = nullptr;
    GLXDrawable  prev_draw = 0;
    GLXDrawable  prev_read = 0;
    Display*     prev_dpy = nullptr;

    // Служебные GL-объекты (создаются лениво под GL scope).
    GLuint scratch_fbo_a = 0;
    GLuint scratch_fbo_b = 0;
    GLuint dummy_vao = 0;
    GLuint push_ring = 0;
    VkDeviceSize push_ring_size = 0;
    VkDeviceSize push_ring_pos = 0;
    GLuint dummy_tex_2d = 0;           // для незаполненных дескрипторов
    GLuint dummy_sampler = 0;
};

// ─────────────────────────────────────────────────────────────────────────────
// Память, буферы, изображения
// ─────────────────────────────────────────────────────────────────────────────

struct VoglMemory {
    VoglDevice* dev = nullptr;
    VkDeviceSize size = 0;
    uint32_t type_index = 0;
    VkMemoryPropertyFlags props = 0;
    GLuint buf = 0;                     // GL buffer (всегда создан)
    uint8_t* map_base = nullptr;        // persistent mapping (host-visible)
    bool mapped = false;
};

struct VoglBuffer {
    VoglDevice* dev = nullptr;
    VkDeviceSize size = 0;
    VkBufferUsageFlags usage = 0;
    VkBufferCreateFlags flags = 0;
    VoglMemory* mem = nullptr;
    VkDeviceSize offset = 0;
    GLuint gl() const;                  // GL buffer памяти (0 если не привязан)
};

struct VoglBufferView {
    VoglBuffer* buffer = nullptr;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkDeviceSize offset = 0;
    VkDeviceSize range = 0;
    GLuint tex = 0;                     // GL_TEXTURE_BUFFER
    GLenum internal = 0;
};

struct VoglImage {
    VoglDevice* dev = nullptr;
    VkImageCreateFlags flags = 0;
    VkImageType type = VK_IMAGE_TYPE_2D;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkExtent3D extent{1, 1, 1};
    uint32_t mip_levels = 1;
    uint32_t array_layers = 1;
    uint32_t samples = 1;
    VkImageUsageFlags usage = 0;
    VkImageTiling tiling = VK_IMAGE_TILING_OPTIMAL;
    const VoglFormatInfo* fi = nullptr;

    GLenum target = 0;
    GLuint tex = 0;                     // создаётся при BindImageMemory
    bool owns_tex = true;
    VoglMemory* mem = nullptr;
    VkDeviceSize offset = 0;
    bool is_swapchain = false;
};

struct VoglImageView {
    VoglImage* image = nullptr;
    VkImageViewType view_type = VK_IMAGE_VIEW_TYPE_2D;
    VkFormat format = VK_FORMAT_UNDEFINED;
    const VoglFormatInfo* fi = nullptr;
    VkImageSubresourceRange range{};
    VkComponentMapping swizzle{};
    GLuint tex = 0;                     // texture или texture view
    GLenum target = 0;                  // target GL-объекта tex
    bool owns_tex = false;
    GLenum internal = 0;
    // Для framebuffer-вложений: уровень в GL-объекте tex.
    uint32_t attach_level = 0;
    uint32_t level_count = 1;
    uint32_t layer_count = 1;
};

struct VoglSampler {
    GLuint id = 0;
    VkSamplerCreateInfo ci{};
};

// ─────────────────────────────────────────────────────────────────────────────
// Шейдеры, дескрипторы, pipeline
// ─────────────────────────────────────────────────────────────────────────────

struct VoglShaderModule {
    std::vector<uint32_t> code;
};

enum class VoglDescClass { None, Ubo, Ssbo, Texture, Image };

inline VoglDescClass vogl_desc_class(VkDescriptorType t) {
    switch (t) {
    case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
    case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC:   return VoglDescClass::Ubo;
    case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:
    case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC:   return VoglDescClass::Ssbo;
    case VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:
    case VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER:     return VoglDescClass::Texture;
    case VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:
    case VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER:     return VoglDescClass::Image;
    default:                                          return VoglDescClass::None;
    }
}

inline bool vogl_desc_is_dynamic(VkDescriptorType t) {
    return t == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC ||
           t == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
}

struct VoglBindingInfo {
    uint32_t binding = 0;
    VkDescriptorType type = VK_DESCRIPTOR_TYPE_SAMPLER;
    uint32_t count = 1;
    VkShaderStageFlags stages = 0;
    std::vector<VoglSampler*> immutable_samplers;
};

struct VoglDescriptorSetLayout {
    std::vector<VoglBindingInfo> bindings;    // отсортированы по binding
    uint32_t dynamic_count = 0;
    const VoglBindingInfo* find(uint32_t binding) const {
        for (const auto& b : bindings) if (b.binding == binding) return &b;
        return nullptr;
    }
    int index_of(uint32_t binding) const {
        for (size_t i = 0; i < bindings.size(); ++i)
            if (bindings[i].binding == binding) return static_cast<int>(i);
        return -1;
    }
};

struct VoglPipelineLayout {
    std::vector<VoglDescriptorSetLayout*> sets;
    std::vector<VkPushConstantRange> push_ranges;
    // Плоские GL-слоты: gl_base[set][индекс binding в layout]; -1 = нет слота.
    // Хранятся здесь (а не в DescriptorSetLayout), т.к. один set layout может
    // входить в разные pipeline layout с разной нумерацией.
    std::vector<std::vector<int32_t>> gl_base;
    // SSBO-слоты-«двойники» для UBO-дескрипторов: gl_ubo_alias[set][индекс binding], -1 = не UBO.
    // Нужны, когда шейдеры pipeline-а переведены UBO→SSBO (блок не выражается в std140):
    // такой UBO-дескриптор привязывается к GL_SHADER_STORAGE_BUFFER в слот-двойник.
    // Слоты выделяются после всех настоящих SSBO, одинаково для всех стадий.
    std::vector<std::vector<int32_t>> gl_ubo_alias;
    uint32_t ubo_alias_total = 0;
    uint32_t push_size = 0;
    uint32_t pc_ubo_binding = 0;              // UBO-слот под push constants
    uint32_t next_texture_unit = 0;           // первые свободные юниты
    uint32_t next_image_unit = 0;
    uint32_t next_ubo = 0;
    uint32_t next_ssbo = 0;
};

struct VoglDescriptor {
    VkDescriptorType type = VK_DESCRIPTOR_TYPE_SAMPLER;
    VoglBuffer* buffer = nullptr;
    VkDeviceSize offset = 0;
    VkDeviceSize range = 0;
    VoglImageView* view = nullptr;
    VoglSampler* sampler = nullptr;
    VoglBufferView* bview = nullptr;
};

struct VoglDescriptorSet {
    VoglDescriptorSetLayout* layout = nullptr;
    VoglDescriptorPool* pool = nullptr;
    std::vector<std::vector<VoglDescriptor>> slots;   // [индекс binding][элемент]
};

struct VoglDescriptorPool {
    VkDescriptorPoolCreateFlags flags = 0;
    uint32_t max_sets = 0;
    std::vector<VoglDescriptorSet*> sets;
};

// Пара «sampled image + sampler», объединённая SPIRV-Cross в один GL sampler.
struct VoglTexPair {
    uint32_t unit = 0;
    uint32_t img_set = 0, img_binding = 0;
    uint32_t smp_set = 0, smp_binding = 0;
    uint32_t count = 1;           // длина массива изображений
    uint32_t smp_count = 1;
};

enum VoglDynamicBits : uint32_t {
    VOGL_DYN_VIEWPORT      = 1u << 0,
    VOGL_DYN_SCISSOR       = 1u << 1,
    VOGL_DYN_LINE_WIDTH    = 1u << 2,
    VOGL_DYN_DEPTH_BIAS    = 1u << 3,
    VOGL_DYN_BLEND_CONST   = 1u << 4,
    VOGL_DYN_DEPTH_BOUNDS  = 1u << 5,
    VOGL_DYN_STENCIL_CMASK = 1u << 6,
    VOGL_DYN_STENCIL_WMASK = 1u << 7,
    VOGL_DYN_STENCIL_REF   = 1u << 8,
};

struct VoglBlendAttachment {
    uint8_t enable = 0;
    uint8_t write_mask = 0xF;
    GLenum src_rgb = GL_ONE, dst_rgb = GL_ZERO, op_rgb = GL_FUNC_ADD;
    GLenum src_a = GL_ONE, dst_a = GL_ZERO, op_a = GL_FUNC_ADD;
};

struct VoglStencilFace {
    GLenum fail = GL_KEEP, pass = GL_KEEP, depth_fail = GL_KEEP, func = GL_ALWAYS;
    uint32_t compare_mask = 0xFF, write_mask = 0xFF, reference = 0;
};

struct VoglFixedState {
    // input assembly
    GLenum topology = GL_TRIANGLES;
    bool prim_restart = false;
    uint32_t patch_vertices = 3;
    // rasterization
    bool depth_clamp = false;
    bool discard = false;
    GLenum polygon_mode = GL_FILL;
    GLenum cull_mode = 0;               // 0 = выключено
    GLenum front_face = GL_CCW;
    bool depth_bias = false;
    float bias_const = 0, bias_clamp = 0, bias_slope = 0;
    float line_width = 1.0f;
    // multisample
    bool sample_shading = false;
    float min_sample_shading = 0.0f;
    bool alpha_to_coverage = false;
    bool alpha_to_one = false;
    bool has_sample_mask = false;
    uint32_t sample_mask = 0xFFFFFFFFu;
    // depth/stencil
    bool depth_test = false;
    bool depth_write = false;
    GLenum depth_func = GL_LESS;
    bool stencil_test = false;
    VoglStencilFace front, back;
    // blend
    uint32_t attachment_count = 0;
    VoglBlendAttachment att[8];
    float blend_const[4] = {0, 0, 0, 0};
    bool logic_op_enable = false;
    GLenum logic_op = GL_COPY;
};

struct VoglPipeline {
    bool compute = false;
    GLuint program = 0;
    VoglPipelineLayout* layout = nullptr;
    VoglRenderPass* render_pass = nullptr;
    uint32_t subpass = 0;
    std::vector<VoglTexPair> pairs;

    VoglFixedState fs;
    uint32_t dynamic_mask = 0;

    std::vector<VkViewport> static_viewports;
    std::vector<VkRect2D> static_scissors;

    GLuint vao = 0;
    std::vector<VkVertexInputBindingDescription> vertex_bindings;
    bool uses_push_constants = false;
    bool ubo_as_ssbo = false;         // все UBO этого pipeline переведены в SSBO (layout.gl_ubo_alias)
    GLint base_instance_loc = -1;     // uniform SPIRV_Cross_BaseInstance (если есть)
    GLint flip_y_loc = -1;            // uniform vogl_flip_y (есть, если VS — последняя стадия)
};

// ─────────────────────────────────────────────────────────────────────────────
// Render pass / framebuffer
// ─────────────────────────────────────────────────────────────────────────────

struct VoglAttachmentDesc {
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint32_t samples = 1;
    VkAttachmentLoadOp load_op = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    VkAttachmentStoreOp store_op = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    VkAttachmentLoadOp stencil_load_op = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    VkAttachmentStoreOp stencil_store_op = VK_ATTACHMENT_STORE_OP_DONT_CARE;
};

struct VoglSubpass {
    std::vector<uint32_t> inputs;
    std::vector<uint32_t> colors;      // VK_ATTACHMENT_UNUSED допустим
    std::vector<uint32_t> resolves;
    uint32_t depth = VK_ATTACHMENT_UNUSED;
};

struct VoglRenderPass {
    std::vector<VoglAttachmentDesc> attachments;
    std::vector<VoglSubpass> subpasses;
};

struct VoglFramebuffer {
    VoglDevice* dev = nullptr;
    std::vector<VoglImageView*> views;
    uint32_t width = 0, height = 0, layers = 1;
    GLuint fbo = 0;                          // создаётся лениво
    // GL attachment point каждого вложения (GL_COLOR_ATTACHMENT0+k и т.д.)
    std::vector<GLenum> gl_attachment;
    std::vector<int> color_index;            // k для цветовых, -1 иначе
};

// ─────────────────────────────────────────────────────────────────────────────
// Синхронизация, запросы
// ─────────────────────────────────────────────────────────────────────────────

struct VoglFence {
    std::mutex m;
    std::condition_variable cv;
    bool signaled = false;
    bool submitted = false;
    GLsync sync = nullptr;
};

struct VoglSemaphore {
    std::atomic<bool> signaled{false};
};

struct VoglEvent {
    std::atomic<bool> set{false};
};

struct VoglQueryPool {
    VkQueryType type = VK_QUERY_TYPE_OCCLUSION;
    uint32_t count = 0;
    std::vector<GLuint> ids;                 // 0 = ещё не создан
    std::vector<uint8_t> issued;
    std::vector<GLenum> targets;
};

// ─────────────────────────────────────────────────────────────────────────────
// Command pool / buffer (определение списка команд — vogl_commands.hpp)
// ─────────────────────────────────────────────────────────────────────────────

struct VoglCommandPool {
    VoglDevice* dev = nullptr;
    VkCommandPoolCreateFlags flags = 0;
    std::vector<VoglCommandBuffer*> buffers;
};

// ─────────────────────────────────────────────────────────────────────────────
// Swapchain
// ─────────────────────────────────────────────────────────────────────────────

struct VoglSwapchain {
    VoglDevice* dev = nullptr;
    Display* dpy = nullptr;
    Window window = 0;
    VkExtent2D extent{0, 0};
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkPresentModeKHR present_mode = VK_PRESENT_MODE_FIFO_KHR;
    std::vector<VoglImage*> images;
    std::vector<GLuint> present_views;       // RGBA8 view без sRGB-декодирования
    uint32_t next_image = 0;

    GLXFBConfig fbc = nullptr;
    GLXWindow gwin = 0;
    GLXContext pctx = nullptr;               // контекст presentation (shared)
    GLuint read_fbo = 0;                     // принадлежит pctx
    int swap_interval = -1;
    bool retired = false;
};

// Реализации методов, зависящих от других структур.
inline GLuint VoglBuffer::gl() const { return mem ? mem->buf : 0; }
