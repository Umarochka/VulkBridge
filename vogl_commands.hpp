#pragma once

// ─────────────────────────────────────────────────────────────────────────────
// vogl_commands.hpp — записанные команды Vulkan (vkCmd*) и VoglCommandBuffer.
//
// vkCmd* только дописывают структуру в cmds. Выполнение (GL-вызовы) происходит
// в vkQueueSubmit — см. cmd_exec.cpp.
// ─────────────────────────────────────────────────────────────────────────────

#include "vogl_objects.hpp"

struct CmdBeginRenderPass {
    VoglRenderPass* rp = nullptr;
    VoglFramebuffer* fb = nullptr;
    VkRect2D area{};
    std::vector<VkClearValue> clears;
};
struct CmdNextSubpass {};
struct CmdEndRenderPass {};

struct CmdBindPipeline {
    VkPipelineBindPoint point = VK_PIPELINE_BIND_POINT_GRAPHICS;
    VoglPipeline* pipeline = nullptr;
};
struct CmdBindDescriptorSets {
    VkPipelineBindPoint point = VK_PIPELINE_BIND_POINT_GRAPHICS;
    VoglPipelineLayout* layout = nullptr;
    uint32_t first_set = 0;
    std::vector<VoglDescriptorSet*> sets;
    std::vector<uint32_t> dynamic_offsets;
};
struct CmdBindVertexBuffers {
    uint32_t first = 0;
    std::vector<VoglBuffer*> buffers;
    std::vector<VkDeviceSize> offsets;
};
struct CmdBindIndexBuffer {
    VoglBuffer* buffer = nullptr;
    VkDeviceSize offset = 0;
    VkIndexType type = VK_INDEX_TYPE_UINT16;
};
struct CmdDraw {
    uint32_t vertex_count, instance_count, first_vertex, first_instance;
};
struct CmdDrawIndexed {
    uint32_t index_count, instance_count, first_index;
    int32_t vertex_offset;
    uint32_t first_instance;
};
struct CmdDrawIndirect {
    VoglBuffer* buffer = nullptr;
    VkDeviceSize offset = 0;
    uint32_t draw_count = 0;
    uint32_t stride = 0;
    bool indexed = false;
};
struct CmdDispatch { uint32_t x, y, z; };
struct CmdDispatchIndirect {
    VoglBuffer* buffer = nullptr;
    VkDeviceSize offset = 0;
};

struct CmdSetViewport { uint32_t first = 0; std::vector<VkViewport> v; };
struct CmdSetScissor  { uint32_t first = 0; std::vector<VkRect2D> v; };
struct CmdSetLineWidth { float width; };
struct CmdSetDepthBias { float constant, clamp, slope; };
struct CmdSetBlendConstants { float c[4]; };
struct CmdSetDepthBounds { float min_d, max_d; };
struct CmdSetStencilCompareMask { VkStencilFaceFlags faces; uint32_t value; };
struct CmdSetStencilWriteMask   { VkStencilFaceFlags faces; uint32_t value; };
struct CmdSetStencilReference   { VkStencilFaceFlags faces; uint32_t value; };

struct CmdPushConstants {
    VoglPipelineLayout* layout = nullptr;
    VkShaderStageFlags stages = 0;
    uint32_t offset = 0;
    std::vector<uint8_t> data;
};

struct CmdCopyBuffer {
    VoglBuffer* src = nullptr;
    VoglBuffer* dst = nullptr;
    std::vector<VkBufferCopy> regions;
};
struct CmdCopyImage {
    VoglImage* src = nullptr;
    VoglImage* dst = nullptr;
    std::vector<VkImageCopy> regions;
};
struct CmdBlitImage {
    VoglImage* src = nullptr;
    VoglImage* dst = nullptr;
    std::vector<VkImageBlit> regions;
    VkFilter filter = VK_FILTER_NEAREST;
};
struct CmdCopyBufferToImage {
    VoglBuffer* buffer = nullptr;
    VoglImage* image = nullptr;
    std::vector<VkBufferImageCopy> regions;
};
struct CmdCopyImageToBuffer {
    VoglImage* image = nullptr;
    VoglBuffer* buffer = nullptr;
    std::vector<VkBufferImageCopy> regions;
};
struct CmdUpdateBuffer {
    VoglBuffer* buffer = nullptr;
    VkDeviceSize offset = 0;
    std::vector<uint8_t> data;
};
struct CmdFillBuffer {
    VoglBuffer* buffer = nullptr;
    VkDeviceSize offset = 0;
    VkDeviceSize size = 0;
    uint32_t data = 0;
};
struct CmdClearColorImage {
    VoglImage* image = nullptr;
    VkClearColorValue color{};
    std::vector<VkImageSubresourceRange> ranges;
};
struct CmdClearDepthStencilImage {
    VoglImage* image = nullptr;
    VkClearDepthStencilValue value{};
    std::vector<VkImageSubresourceRange> ranges;
};
struct CmdClearAttachments {
    std::vector<VkClearAttachment> attachments;
    std::vector<VkClearRect> rects;
};
struct CmdResolveImage {
    VoglImage* src = nullptr;
    VoglImage* dst = nullptr;
    std::vector<VkImageResolve> regions;
};

struct CmdPipelineBarrier {
    VkPipelineStageFlags src_stage = 0, dst_stage = 0;
    VkAccessFlags src_access = 0, dst_access = 0;
};
struct CmdSetEvent   { VoglEvent* event = nullptr; };
struct CmdResetEvent { VoglEvent* event = nullptr; };
struct CmdWaitEvents {
    VkAccessFlags src_access = 0, dst_access = 0;
};

struct CmdExecuteCommands { std::vector<VoglCommandBuffer*> buffers; };

struct CmdBeginQuery {
    VoglQueryPool* pool = nullptr;
    uint32_t index = 0;
    VkQueryControlFlags flags = 0;
};
struct CmdEndQuery { VoglQueryPool* pool = nullptr; uint32_t index = 0; };
struct CmdResetQueryPool { VoglQueryPool* pool = nullptr; uint32_t first = 0, count = 0; };
struct CmdWriteTimestamp { VoglQueryPool* pool = nullptr; uint32_t index = 0; };
struct CmdCopyQueryPoolResults {
    VoglQueryPool* pool = nullptr;
    uint32_t first = 0, count = 0;
    VoglBuffer* buffer = nullptr;
    VkDeviceSize offset = 0, stride = 0;
    VkQueryResultFlags flags = 0;
};

using VoglCmd = std::variant<
    CmdBeginRenderPass, CmdNextSubpass, CmdEndRenderPass,
    CmdBindPipeline, CmdBindDescriptorSets, CmdBindVertexBuffers, CmdBindIndexBuffer,
    CmdDraw, CmdDrawIndexed, CmdDrawIndirect, CmdDispatch, CmdDispatchIndirect,
    CmdSetViewport, CmdSetScissor, CmdSetLineWidth, CmdSetDepthBias,
    CmdSetBlendConstants, CmdSetDepthBounds, CmdSetStencilCompareMask,
    CmdSetStencilWriteMask, CmdSetStencilReference, CmdPushConstants,
    CmdCopyBuffer, CmdCopyImage, CmdBlitImage, CmdCopyBufferToImage,
    CmdCopyImageToBuffer, CmdUpdateBuffer, CmdFillBuffer, CmdClearColorImage,
    CmdClearDepthStencilImage, CmdClearAttachments, CmdResolveImage,
    CmdPipelineBarrier, CmdSetEvent, CmdResetEvent, CmdWaitEvents,
    CmdExecuteCommands, CmdBeginQuery, CmdEndQuery, CmdResetQueryPool,
    CmdWriteTimestamp, CmdCopyQueryPoolResults>;

struct VoglCommandBuffer {
    VK_LOADER_DATA loader_data{};
    VoglCommandPool* pool = nullptr;
    VkCommandBufferLevel level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    bool recording = false;
    bool executable = false;
    VkCommandBufferUsageFlags usage = 0;
    VkResult error = VK_SUCCESS;
    std::vector<VoglCmd> cmds;
};
