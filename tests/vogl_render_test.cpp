// ─────────────────────────────────────────────────────────────────────────────
// vogl_render_test — сквозные проверки VOGL без окна (offscreen):
//   A. вершинный буфер + push constants + render pass + порядок обхода граней
//   B. текстура (staging → image), sampler, UBO, раздельные image/sampler
//   C. compute shader + SSBO + барьер + чтение на CPU
// Запуск: VK_DRIVER_FILES=<build>/icd_test/vogl_icd.json ./vogl_render_test
// Код возврата 0 — все проверки пройдены.
// ─────────────────────────────────────────────────────────────────────────────

#include <vulkan/vulkan.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tri.vert.spv.h"
#include "tri.frag.spv.h"
#include "tex.vert.spv.h"
#include "tex.frag.spv.h"
#include "comp.comp.spv.h"

#define CHECK(expr) do { VkResult r_ = (expr); if (r_ != VK_SUCCESS) { \
    std::fprintf(stderr, "FAIL %s:%d: %s -> %d\n", __FILE__, __LINE__, #expr, static_cast<int>(r_)); \
    return false; } } while (0)
#define EXPECT(cond, ...) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
    std::fprintf(stderr, __VA_ARGS__); std::fprintf(stderr, "\n"); return false; } } while (0)

namespace {

constexpr uint32_t W = 64, H = 64;

struct Ctx {
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties mem{};
};

struct Buf {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* map = nullptr;
    VkDeviceSize size = 0;
};

uint32_t find_memory(const Ctx& c, uint32_t bits, VkMemoryPropertyFlags want) {
    for (uint32_t i = 0; i < c.mem.memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (c.mem.memoryTypes[i].propertyFlags & want) == want) return i;
    return UINT32_MAX;
}

bool make_buffer(const Ctx& c, VkDeviceSize size, VkBufferUsageFlags usage, Buf* out) {
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size; bi.usage = usage; bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    CHECK(vkCreateBuffer(c.device, &bi, nullptr, &out->buffer));
    VkMemoryRequirements mr;
    vkGetBufferMemoryRequirements(c.device, out->buffer, &mr);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = find_memory(c, mr.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    EXPECT(ai.memoryTypeIndex != UINT32_MAX, "нет host-visible памяти");
    CHECK(vkAllocateMemory(c.device, &ai, nullptr, &out->memory));
    CHECK(vkBindBufferMemory(c.device, out->buffer, out->memory, 0));
    CHECK(vkMapMemory(c.device, out->memory, 0, VK_WHOLE_SIZE, 0, &out->map));
    out->size = size;
    return true;
}

bool make_image(const Ctx& c, VkFormat fmt, uint32_t w, uint32_t h, VkImageUsageFlags usage,
                VkImage* img, VkDeviceMemory* mem, VkImageView* view) {
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D; ii.format = fmt; ii.extent = {w, h, 1};
    ii.mipLevels = 1; ii.arrayLayers = 1; ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL; ii.usage = usage;
    ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE; ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    CHECK(vkCreateImage(c.device, &ii, nullptr, img));
    VkMemoryRequirements mr;
    vkGetImageMemoryRequirements(c.device, *img, &mr);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = find_memory(c, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    EXPECT(ai.memoryTypeIndex != UINT32_MAX, "нет device-local памяти для изображения");
    CHECK(vkAllocateMemory(c.device, &ai, nullptr, mem));
    CHECK(vkBindImageMemory(c.device, *img, *mem, 0));
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = *img; vi.viewType = VK_IMAGE_VIEW_TYPE_2D; vi.format = fmt;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    CHECK(vkCreateImageView(c.device, &vi, nullptr, view));
    return true;
}

bool make_shader(const Ctx& c, const uint32_t* code, size_t bytes, VkShaderModule* m) {
    VkShaderModuleCreateInfo si{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    si.codeSize = bytes; si.pCode = code;
    CHECK(vkCreateShaderModule(c.device, &si, nullptr, m));
    return true;
}

bool submit_and_wait(const Ctx& c, VkCommandBuffer cb) {
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence fence;
    CHECK(vkCreateFence(c.device, &fi, nullptr, &fence));
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1; si.pCommandBuffers = &cb;
    CHECK(vkQueueSubmit(c.queue, 1, &si, fence));
    CHECK(vkWaitForFences(c.device, 1, &fence, VK_TRUE, 10ull * 1000 * 1000 * 1000));
    vkDestroyFence(c.device, fence, nullptr);
    return true;
}

bool begin_cb(const Ctx& c, VkCommandBuffer* cb) {
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = c.pool; ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; ai.commandBufferCount = 1;
    CHECK(vkAllocateCommandBuffers(c.device, &ai, cb));
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    CHECK(vkBeginCommandBuffer(*cb, &bi));
    return true;
}

bool make_render_pass(const Ctx& c, VkRenderPass* rp) {
    VkAttachmentDescription a{};
    a.format = VK_FORMAT_R8G8B8A8_UNORM; a.samples = VK_SAMPLE_COUNT_1_BIT;
    a.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    a.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED; a.finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sp{};
    sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sp.colorAttachmentCount = 1; sp.pColorAttachments = &ref;
    VkRenderPassCreateInfo ri{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    ri.attachmentCount = 1; ri.pAttachments = &a; ri.subpassCount = 1; ri.pSubpasses = &sp;
    CHECK(vkCreateRenderPass(c.device, &ri, nullptr, rp));
    return true;
}

bool make_pipeline(const Ctx& c, VkRenderPass rp, VkPipelineLayout layout,
                   VkShaderModule vs, VkShaderModule fs,
                   const VkPipelineVertexInputStateCreateInfo* vin, VkCullModeFlags cull,
                   VkPipeline* out)
{
    VkPipelineShaderStageCreateInfo st[2]{};
    st[0].sType = st[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT; st[0].module = vs; st[0].pName = "main";
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; st[1].module = fs; st[1].pName = "main";
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkViewport vp{0, 0, static_cast<float>(W), static_cast<float>(H), 0, 1};
    VkRect2D sc{{0, 0}, {W, H}};
    VkPipelineViewportStateCreateInfo vps{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vps.viewportCount = 1; vps.pViewports = &vp; vps.scissorCount = 1; vps.pScissors = &sc;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL; rs.cullMode = cull;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState ba{};
    ba.colorWriteMask = 0xF;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 1; cb.pAttachments = &ba;
    VkGraphicsPipelineCreateInfo pi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    pi.stageCount = 2; pi.pStages = st; pi.pVertexInputState = vin; pi.pInputAssemblyState = &ia;
    pi.pViewportState = &vps; pi.pRasterizationState = &rs; pi.pMultisampleState = &ms;
    pi.pColorBlendState = &cb; pi.layout = layout; pi.renderPass = rp; pi.subpass = 0;
    CHECK(vkCreateGraphicsPipelines(c.device, VK_NULL_HANDLE, 1, &pi, nullptr, out));
    return true;
}

struct Target {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkFramebuffer fb = VK_NULL_HANDLE;
    Buf readback;
};

bool make_target(const Ctx& c, VkRenderPass rp, Target* t) {
    if (!make_image(c, VK_FORMAT_R8G8B8A8_UNORM, W, H,
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                    &t->image, &t->memory, &t->view)) return false;
    VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fi.renderPass = rp; fi.attachmentCount = 1; fi.pAttachments = &t->view;
    fi.width = W; fi.height = H; fi.layers = 1;
    CHECK(vkCreateFramebuffer(c.device, &fi, nullptr, &t->fb));
    return make_buffer(c, W * H * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, &t->readback);
}

void record_readback(VkCommandBuffer cb, const Target& t) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT; b.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL; b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = t.image; b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &b);
    VkBufferImageCopy r{};
    r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    r.imageExtent = {W, H, 1};
    vkCmdCopyImageToBuffer(cb, t.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t.readback.buffer, 1, &r);
}

struct Px { int r, g, b, a; };
Px pixel(const Target& t, uint32_t x, uint32_t y) {
    const uint8_t* p = static_cast<const uint8_t*>(t.readback.map) + (y * W + x) * 4;
    return {p[0], p[1], p[2], p[3]};
}
bool near(Px p, int r, int g, int b, int tol) {
    return std::abs(p.r - r) <= tol && std::abs(p.g - g) <= tol && std::abs(p.b - b) <= tol;
}

// ═════════════════════════════════════════════════════════════════════════════
// A. Треугольник
// ═════════════════════════════════════════════════════════════════════════════
bool test_triangle(const Ctx& c) {
    VkRenderPass rp;
    if (!make_render_pass(c, &rp)) return false;
    Target t;
    if (!make_target(c, rp, &t)) return false;

    // Вершины обходятся против часовой стрелки в системе Vulkan (Y вниз):
    // левый-низ → правый-низ → верх. При cull BACK + frontFace CCW треугольник
    // обязан быть виден.
    const float verts[] = {
        -0.5f,  0.5f,  1, 0, 0,
         0.5f,  0.5f,  0, 1, 0,
         0.0f, -0.5f,  0, 0, 1,
    };
    Buf vb;
    if (!make_buffer(c, sizeof(verts), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, &vb)) return false;
    std::memcpy(vb.map, verts, sizeof(verts));

    VkShaderModule vs, fs;
    if (!make_shader(c, spv_tri_vert, sizeof(spv_tri_vert), &vs)) return false;
    if (!make_shader(c, spv_tri_frag, sizeof(spv_tri_frag), &fs)) return false;

    VkPushConstantRange pcr{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 16};
    VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    li.pushConstantRangeCount = 1; li.pPushConstantRanges = &pcr;
    VkPipelineLayout layout;
    CHECK(vkCreatePipelineLayout(c.device, &li, nullptr, &layout));

    VkVertexInputBindingDescription bind{0, 20, VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription attrs[2] = {
        {0, 0, VK_FORMAT_R32G32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 8}};
    VkPipelineVertexInputStateCreateInfo vin{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vin.vertexBindingDescriptionCount = 1; vin.pVertexBindingDescriptions = &bind;
    vin.vertexAttributeDescriptionCount = 2; vin.pVertexAttributeDescriptions = attrs;
    VkPipeline pipe;
    if (!make_pipeline(c, rp, layout, vs, fs, &vin, VK_CULL_MODE_BACK_BIT, &pipe)) return false;

    VkCommandBuffer cb;
    if (!begin_cb(c, &cb)) return false;
    VkClearValue clear{}; clear.color = {{0, 0, 1, 1}};
    VkRenderPassBeginInfo bi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    bi.renderPass = rp; bi.framebuffer = t.fb; bi.renderArea = {{0, 0}, {W, H}};
    bi.clearValueCount = 1; bi.pClearValues = &clear;
    vkCmdBeginRenderPass(cb, &bi, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    const float tint[4] = {1, 1, 1, 1};
    vkCmdPushConstants(cb, layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 16, tint);
    VkDeviceSize off = 0;
    vkCmdBindVertexBuffers(cb, 0, 1, &vb.buffer, &off);
    vkCmdDraw(cb, 3, 1, 0, 0);
    vkCmdEndRenderPass(cb);
    record_readback(cb, t);
    CHECK(vkEndCommandBuffer(cb));
    if (!submit_and_wait(c, cb)) return false;

    const Px corner = pixel(t, 2, 2);
    EXPECT(near(corner, 0, 0, 255, 3), "угол должен быть цвета очистки (0,0,255), получено (%d,%d,%d)", corner.r, corner.g, corner.b);
    const Px mid = pixel(t, 32, 37);   // центр масс треугольника
    EXPECT(near(mid, 85, 85, 85, 25), "центр треугольника ~(85,85,85), получено (%d,%d,%d) — "
           "если это (0,0,255), грани отбракованы: неверный порядок обхода", mid.r, mid.g, mid.b);
    const Px top = pixel(t, 32, 19);   // близко к верхней (синей) вершине
    EXPECT(top.b > 150 && top.r < 70, "у верхней вершины ожидается синий, получено (%d,%d,%d) — "
           "возможно, изображение перевёрнуто по Y", top.r, top.g, top.b);
    const Px bl = pixel(t, 20, 45);    // близко к левой-нижней (красной) вершине
    EXPECT(bl.r > 100 && bl.r > bl.g, "у левой-нижней вершины ожидается красный, получено (%d,%d,%d)", bl.r, bl.g, bl.b);
    return true;
}

// ═════════════════════════════════════════════════════════════════════════════
// B. Текстура + UBO + раздельные image/sampler
// ═════════════════════════════════════════════════════════════════════════════
bool test_texture(const Ctx& c) {
    VkRenderPass rp;
    if (!make_render_pass(c, &rp)) return false;
    Target t;
    if (!make_target(c, rp, &t)) return false;

    // Текстура 2x2: строка 0: красный, зелёный; строка 1: синий, жёлтый.
    const uint8_t texels[16] = {255, 0, 0, 255,   0, 255, 0, 255,
                                0, 0, 255, 255,   255, 255, 0, 255};
    Buf staging;
    if (!make_buffer(c, sizeof(texels), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &staging)) return false;
    std::memcpy(staging.map, texels, sizeof(texels));
    VkImage tex; VkDeviceMemory texmem; VkImageView texview;
    if (!make_image(c, VK_FORMAT_R8G8B8A8_UNORM, 2, 2,
                    VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, &tex, &texmem, &texview)) return false;

    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_NEAREST; si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.maxLod = 1.0f;
    VkSampler sampler;
    CHECK(vkCreateSampler(c.device, &si, nullptr, &sampler));

    const float scale[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    Buf ubo;
    if (!make_buffer(c, 256, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, &ubo)) return false;
    std::memcpy(ubo.map, scale, sizeof(scale));

    VkDescriptorSetLayoutBinding binds[3] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {2, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
    VkDescriptorSetLayoutCreateInfo dli{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dli.bindingCount = 3; dli.pBindings = binds;
    VkDescriptorSetLayout dsl;
    CHECK(vkCreateDescriptorSetLayout(c.device, &dli, nullptr, &dsl));
    VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    li.setLayoutCount = 1; li.pSetLayouts = &dsl;
    VkPipelineLayout layout;
    CHECK(vkCreatePipelineLayout(c.device, &li, nullptr, &layout));

    VkDescriptorPoolSize ps[3] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1}, {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1},
                                  {VK_DESCRIPTOR_TYPE_SAMPLER, 1}};
    VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpi.maxSets = 1; dpi.poolSizeCount = 3; dpi.pPoolSizes = ps;
    VkDescriptorPool dpool;
    CHECK(vkCreateDescriptorPool(c.device, &dpi, nullptr, &dpool));
    VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dai.descriptorPool = dpool; dai.descriptorSetCount = 1; dai.pSetLayouts = &dsl;
    VkDescriptorSet set;
    CHECK(vkAllocateDescriptorSets(c.device, &dai, &set));

    VkDescriptorBufferInfo bufinfo{ubo.buffer, 0, 16};
    VkDescriptorImageInfo imginfo{VK_NULL_HANDLE, texview, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkDescriptorImageInfo smpinfo{sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
    VkWriteDescriptorSet w[3]{};
    for (auto& x : w) { x.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; x.dstSet = set; x.descriptorCount = 1; }
    w[0].dstBinding = 0; w[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER; w[0].pBufferInfo = &bufinfo;
    w[1].dstBinding = 1; w[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE; w[1].pImageInfo = &imginfo;
    w[2].dstBinding = 2; w[2].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER; w[2].pImageInfo = &smpinfo;
    vkUpdateDescriptorSets(c.device, 3, w, 0, nullptr);

    VkShaderModule vs, fs;
    if (!make_shader(c, spv_tex_vert, sizeof(spv_tex_vert), &vs)) return false;
    if (!make_shader(c, spv_tex_frag, sizeof(spv_tex_frag), &fs)) return false;
    VkPipelineVertexInputStateCreateInfo vin{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipeline pipe;
    if (!make_pipeline(c, rp, layout, vs, fs, &vin, VK_CULL_MODE_NONE, &pipe)) return false;

    VkCommandBuffer cb;
    if (!begin_cb(c, &cb)) return false;
    VkImageMemoryBarrier to_dst{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    to_dst.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    to_dst.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED; to_dst.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    to_dst.srcQueueFamilyIndex = to_dst.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_dst.image = tex; to_dst.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                         0, nullptr, 0, nullptr, 1, &to_dst);
    VkBufferImageCopy cr{};
    cr.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; cr.imageExtent = {2, 2, 1};
    vkCmdCopyBufferToImage(cb, staging.buffer, tex, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &cr);
    VkImageMemoryBarrier to_read = to_dst;
    to_read.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; to_read.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    to_read.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; to_read.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
                         0, nullptr, 0, nullptr, 1, &to_read);

    VkClearValue clear{}; clear.color = {{0, 0, 0, 1}};
    VkRenderPassBeginInfo bi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    bi.renderPass = rp; bi.framebuffer = t.fb; bi.renderArea = {{0, 0}, {W, H}};
    bi.clearValueCount = 1; bi.pClearValues = &clear;
    vkCmdBeginRenderPass(cb, &bi, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set, 0, nullptr);
    vkCmdDraw(cb, 3, 1, 0, 0);
    vkCmdEndRenderPass(cb);
    record_readback(cb, t);
    CHECK(vkEndCommandBuffer(cb));
    if (!submit_and_wait(c, cb)) return false;

    const Px tl = pixel(t, W / 4, H / 4), tr = pixel(t, 3 * W / 4, H / 4);
    const Px bl = pixel(t, W / 4, 3 * H / 4), br = pixel(t, 3 * W / 4, 3 * H / 4);
    EXPECT(near(tl, 255, 0, 0, 3), "верх-лево: красный, получено (%d,%d,%d)", tl.r, tl.g, tl.b);
    EXPECT(near(tr, 0, 255, 0, 3), "верх-право: зелёный, получено (%d,%d,%d)", tr.r, tr.g, tr.b);
    EXPECT(near(bl, 0, 0, 255, 3), "низ-лево: синий, получено (%d,%d,%d)", bl.r, bl.g, bl.b);
    EXPECT(near(br, 255, 255, 0, 3), "низ-право: жёлтый, получено (%d,%d,%d)", br.r, br.g, br.b);
    return true;
}

// ═════════════════════════════════════════════════════════════════════════════
// C. Compute + SSBO
// ═════════════════════════════════════════════════════════════════════════════
bool test_compute(const Ctx& c) {
    constexpr uint32_t N = 256;
    Buf ssbo;
    if (!make_buffer(c, N * 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &ssbo)) return false;
    std::memset(ssbo.map, 0xFF, N * 4);

    VkDescriptorSetLayoutBinding b{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo dli{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dli.bindingCount = 1; dli.pBindings = &b;
    VkDescriptorSetLayout dsl;
    CHECK(vkCreateDescriptorSetLayout(c.device, &dli, nullptr, &dsl));
    VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    li.setLayoutCount = 1; li.pSetLayouts = &dsl;
    VkPipelineLayout layout;
    CHECK(vkCreatePipelineLayout(c.device, &li, nullptr, &layout));

    VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1};
    VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpi.maxSets = 1; dpi.poolSizeCount = 1; dpi.pPoolSizes = &ps;
    VkDescriptorPool dpool;
    CHECK(vkCreateDescriptorPool(c.device, &dpi, nullptr, &dpool));
    VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dai.descriptorPool = dpool; dai.descriptorSetCount = 1; dai.pSetLayouts = &dsl;
    VkDescriptorSet set;
    CHECK(vkAllocateDescriptorSets(c.device, &dai, &set));
    VkDescriptorBufferInfo bufinfo{ssbo.buffer, 0, VK_WHOLE_SIZE};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = set; w.dstBinding = 0; w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER; w.pBufferInfo = &bufinfo;
    vkUpdateDescriptorSets(c.device, 1, &w, 0, nullptr);

    VkShaderModule cs;
    if (!make_shader(c, spv_comp_comp, sizeof(spv_comp_comp), &cs)) return false;
    VkComputePipelineCreateInfo pi{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    pi.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, cs, "main", nullptr};
    pi.layout = layout;
    VkPipeline pipe;
    CHECK(vkCreateComputePipelines(c.device, VK_NULL_HANDLE, 1, &pi, nullptr, &pipe));

    VkCommandBuffer cb;
    if (!begin_cb(c, &cb)) return false;
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, nullptr);
    vkCmdDispatch(cb, N / 64, 1, 1);
    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT; mb.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0,
                         1, &mb, 0, nullptr, 0, nullptr);
    CHECK(vkEndCommandBuffer(cb));
    if (!submit_and_wait(c, cb)) return false;

    const uint32_t* out = static_cast<const uint32_t*>(ssbo.map);
    for (uint32_t i = 0; i < N; ++i)
        EXPECT(out[i] == i * 3u + 1u, "SSBO[%u] = %u, ожидалось %u", i, out[i], i * 3u + 1u);
    return true;
}

} // namespace

int main() {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "vogl_render_test"; app.apiVersion = VK_API_VERSION_1_0;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    Ctx c;
    if (vkCreateInstance(&ici, nullptr, &c.instance) != VK_SUCCESS) { std::fprintf(stderr, "vkCreateInstance failed\n"); return 10; }
    uint32_t n = 1;
    if (vkEnumeratePhysicalDevices(c.instance, &n, &c.phys) < 0 || n == 0) { std::fprintf(stderr, "нет устройств\n"); return 11; }
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(c.phys, &props);
    std::printf("Устройство: %s\n", props.deviceName);
    vkGetPhysicalDeviceMemoryProperties(c.phys, &c.mem);

    float prio = 1.0f;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex = 0; qi.queueCount = 1; qi.pQueuePriorities = &prio;
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    di.queueCreateInfoCount = 1; di.pQueueCreateInfos = &qi;
    if (vkCreateDevice(c.phys, &di, nullptr, &c.device) != VK_SUCCESS) { std::fprintf(stderr, "vkCreateDevice failed\n"); return 12; }
    vkGetDeviceQueue(c.device, 0, 0, &c.queue);
    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.queueFamilyIndex = 0;
    if (vkCreateCommandPool(c.device, &pci, nullptr, &c.pool) != VK_SUCCESS) return 13;

    struct { const char* name; bool (*fn)(const Ctx&); } tests[] = {
        {"A: треугольник (vertex buffer, push constants, winding)", test_triangle},
        {"B: текстура + UBO + раздельные image/sampler", test_texture},
        {"C: compute + SSBO", test_compute},
    };
    int failed = 0;
    for (auto& t : tests) {
        const bool ok = t.fn(c);
        std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", t.name);
        if (!ok) ++failed;
    }
    std::printf("Итого: %d из %zu проверок не пройдено\n", failed, sizeof(tests) / sizeof(tests[0]));
    return failed ? 1 : 0;
}
