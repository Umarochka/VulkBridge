// ─────────────────────────────────────────────────────────────────────────────
// cmd_record.cpp — VkCommandPool / VkCommandBuffer и запись команд vkCmd*.
//
// Записанные команды выполняются в vkQueueSubmit (cmd_exec.cpp).
// ─────────────────────────────────────────────────────────────────────────────

#include "vogl_commands.hpp"

namespace {

VoglCommandBuffer* cb_of(VkCommandBuffer h) { return vogl_from<VoglCommandBuffer>(h); }

template <typename C>
void rec(VkCommandBuffer h, C&& c) {
    VoglCommandBuffer* cb = cb_of(h);
    if (!cb || !cb->recording) {
        vogl_log_warn("vkCmd* вне vkBeginCommandBuffer/vkEndCommandBuffer — команда пропущена");
        return;
    }
    cb->cmds.emplace_back(std::forward<C>(c));
}

} // namespace

// ═════════════════════════════════════════════════════════════════════════════
// Command pool
// ═════════════════════════════════════════════════════════════════════════════

VkResult VKAPI_CALL vogl_CreateCommandPool(
    VkDevice device, const VkCommandPoolCreateInfo* pInfo,
    const VkAllocationCallbacks*, VkCommandPool* pPool)
{
    vogl_log_call(__func__);
    if (!device || !pInfo || !pPool) return VK_ERROR_INITIALIZATION_FAILED;
    auto* p = new (std::nothrow) VoglCommandPool();
    if (!p) return VK_ERROR_OUT_OF_HOST_MEMORY;
    p->dev = vogl_from<VoglDevice>(device);
    p->flags = pInfo->flags;
    *pPool = vogl_to<VkCommandPool>(p);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_DestroyCommandPool(VkDevice, VkCommandPool pool, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    if (!pool) return;
    auto* p = vogl_from<VoglCommandPool>(pool);
    for (auto* cb : p->buffers) delete cb;
    delete p;
}

VkResult VKAPI_CALL vogl_ResetCommandPool(VkDevice, VkCommandPool pool, VkCommandPoolResetFlags) {
    vogl_log_call(__func__);
    auto* p = vogl_from<VoglCommandPool>(pool);
    for (auto* cb : p->buffers) {
        cb->cmds.clear();
        cb->recording = false;
        cb->executable = false;
        cb->error = VK_SUCCESS;
    }
    return VK_SUCCESS;
}

VkResult VKAPI_CALL vogl_AllocateCommandBuffers(
    VkDevice, const VkCommandBufferAllocateInfo* pInfo, VkCommandBuffer* pBuffers)
{
    vogl_log_call(__func__);
    if (!pInfo || !pBuffers) return VK_ERROR_INITIALIZATION_FAILED;
    auto* pool = vogl_from<VoglCommandPool>(pInfo->commandPool);
    for (uint32_t i = 0; i < pInfo->commandBufferCount; ++i) {
        auto* cb = new (std::nothrow) VoglCommandBuffer();
        if (!cb) {
            for (uint32_t k = 0; k < i; ++k) {
                auto* done = cb_of(pBuffers[k]);
                pool->buffers.erase(std::remove(pool->buffers.begin(), pool->buffers.end(), done), pool->buffers.end());
                delete done;
                pBuffers[k] = VK_NULL_HANDLE;
            }
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
        cb->loader_data.loaderMagic = ICD_LOADER_MAGIC;
        cb->pool = pool;
        cb->level = pInfo->level;
        pool->buffers.push_back(cb);
        pBuffers[i] = vogl_to<VkCommandBuffer>(cb);
    }
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_FreeCommandBuffers(VkDevice, VkCommandPool pool, uint32_t count, const VkCommandBuffer* pBuffers) {
    vogl_log_call(__func__);
    auto* p = vogl_from<VoglCommandPool>(pool);
    for (uint32_t i = 0; i < count; ++i) {
        if (!pBuffers[i]) continue;
        auto* cb = cb_of(pBuffers[i]);
        p->buffers.erase(std::remove(p->buffers.begin(), p->buffers.end(), cb), p->buffers.end());
        delete cb;
    }
}

VkResult VKAPI_CALL vogl_ResetCommandBuffer(VkCommandBuffer h, VkCommandBufferResetFlags) {
    vogl_log_call(__func__);
    auto* cb = cb_of(h);
    cb->cmds.clear();
    cb->recording = false;
    cb->executable = false;
    cb->error = VK_SUCCESS;
    return VK_SUCCESS;
}

VkResult VKAPI_CALL vogl_BeginCommandBuffer(VkCommandBuffer h, const VkCommandBufferBeginInfo* pInfo) {
    vogl_log_call(__func__);
    auto* cb = cb_of(h);
    if (!pInfo) return VK_ERROR_INITIALIZATION_FAILED;
    cb->cmds.clear();
    cb->recording = true;
    cb->executable = false;
    cb->usage = pInfo->flags;
    cb->error = VK_SUCCESS;
    return VK_SUCCESS;
}

VkResult VKAPI_CALL vogl_EndCommandBuffer(VkCommandBuffer h) {
    vogl_log_call(__func__);
    auto* cb = cb_of(h);
    cb->recording = false;
    cb->executable = true;
    return cb->error;
}

// ═════════════════════════════════════════════════════════════════════════════
// Render pass
// ═════════════════════════════════════════════════════════════════════════════

void VKAPI_CALL vogl_CmdBeginRenderPass(VkCommandBuffer h, const VkRenderPassBeginInfo* pInfo, VkSubpassContents) {
    CmdBeginRenderPass c;
    c.rp = vogl_from<VoglRenderPass>(pInfo->renderPass);
    c.fb = vogl_from<VoglFramebuffer>(pInfo->framebuffer);
    c.area = pInfo->renderArea;
    if (pInfo->pClearValues)
        c.clears.assign(pInfo->pClearValues, pInfo->pClearValues + pInfo->clearValueCount);
    rec(h, std::move(c));
}
void VKAPI_CALL vogl_CmdNextSubpass(VkCommandBuffer h, VkSubpassContents) { rec(h, CmdNextSubpass{}); }
void VKAPI_CALL vogl_CmdEndRenderPass(VkCommandBuffer h) { rec(h, CmdEndRenderPass{}); }

// ═════════════════════════════════════════════════════════════════════════════
// Привязки и отрисовка
// ═════════════════════════════════════════════════════════════════════════════

void VKAPI_CALL vogl_CmdBindPipeline(VkCommandBuffer h, VkPipelineBindPoint point, VkPipeline pipeline) {
    rec(h, CmdBindPipeline{point, vogl_from<VoglPipeline>(pipeline)});
}

void VKAPI_CALL vogl_CmdBindDescriptorSets(
    VkCommandBuffer h, VkPipelineBindPoint point, VkPipelineLayout layout, uint32_t first,
    uint32_t count, const VkDescriptorSet* pSets, uint32_t dynCount, const uint32_t* pDyn)
{
    CmdBindDescriptorSets c;
    c.point = point;
    c.layout = vogl_from<VoglPipelineLayout>(layout);
    c.first_set = first;
    for (uint32_t i = 0; i < count; ++i) c.sets.push_back(vogl_from<VoglDescriptorSet>(pSets[i]));
    if (pDyn) c.dynamic_offsets.assign(pDyn, pDyn + dynCount);
    rec(h, std::move(c));
}

void VKAPI_CALL vogl_CmdBindVertexBuffers(
    VkCommandBuffer h, uint32_t first, uint32_t count, const VkBuffer* pBuffers, const VkDeviceSize* pOffsets)
{
    CmdBindVertexBuffers c;
    c.first = first;
    for (uint32_t i = 0; i < count; ++i) {
        c.buffers.push_back(vogl_from<VoglBuffer>(pBuffers[i]));
        c.offsets.push_back(pOffsets[i]);
    }
    rec(h, std::move(c));
}

void VKAPI_CALL vogl_CmdBindIndexBuffer(VkCommandBuffer h, VkBuffer buffer, VkDeviceSize offset, VkIndexType type) {
    rec(h, CmdBindIndexBuffer{vogl_from<VoglBuffer>(buffer), offset, type});
}

void VKAPI_CALL vogl_CmdDraw(VkCommandBuffer h, uint32_t vc, uint32_t ic, uint32_t fv, uint32_t fi) {
    rec(h, CmdDraw{vc, ic, fv, fi});
}
void VKAPI_CALL vogl_CmdDrawIndexed(VkCommandBuffer h, uint32_t ic, uint32_t inst, uint32_t fi, int32_t vo, uint32_t fin) {
    rec(h, CmdDrawIndexed{ic, inst, fi, vo, fin});
}
void VKAPI_CALL vogl_CmdDrawIndirect(VkCommandBuffer h, VkBuffer b, VkDeviceSize o, uint32_t count, uint32_t stride) {
    rec(h, CmdDrawIndirect{vogl_from<VoglBuffer>(b), o, count, stride, false});
}
void VKAPI_CALL vogl_CmdDrawIndexedIndirect(VkCommandBuffer h, VkBuffer b, VkDeviceSize o, uint32_t count, uint32_t stride) {
    rec(h, CmdDrawIndirect{vogl_from<VoglBuffer>(b), o, count, stride, true});
}
void VKAPI_CALL vogl_CmdDispatch(VkCommandBuffer h, uint32_t x, uint32_t y, uint32_t z) { rec(h, CmdDispatch{x, y, z}); }
void VKAPI_CALL vogl_CmdDispatchIndirect(VkCommandBuffer h, VkBuffer b, VkDeviceSize o) {
    rec(h, CmdDispatchIndirect{vogl_from<VoglBuffer>(b), o});
}

// ═════════════════════════════════════════════════════════════════════════════
// Динамическое состояние
// ═════════════════════════════════════════════════════════════════════════════

void VKAPI_CALL vogl_CmdSetViewport(VkCommandBuffer h, uint32_t first, uint32_t count, const VkViewport* p) {
    CmdSetViewport c; c.first = first; c.v.assign(p, p + count); rec(h, std::move(c));
}
void VKAPI_CALL vogl_CmdSetScissor(VkCommandBuffer h, uint32_t first, uint32_t count, const VkRect2D* p) {
    CmdSetScissor c; c.first = first; c.v.assign(p, p + count); rec(h, std::move(c));
}
void VKAPI_CALL vogl_CmdSetLineWidth(VkCommandBuffer h, float w) { rec(h, CmdSetLineWidth{w}); }
void VKAPI_CALL vogl_CmdSetDepthBias(VkCommandBuffer h, float c, float cl, float s) { rec(h, CmdSetDepthBias{c, cl, s}); }
void VKAPI_CALL vogl_CmdSetBlendConstants(VkCommandBuffer h, const float c[4]) {
    CmdSetBlendConstants x; std::memcpy(x.c, c, sizeof(x.c)); rec(h, x);
}
void VKAPI_CALL vogl_CmdSetDepthBounds(VkCommandBuffer h, float mn, float mx) { rec(h, CmdSetDepthBounds{mn, mx}); }
void VKAPI_CALL vogl_CmdSetStencilCompareMask(VkCommandBuffer h, VkStencilFaceFlags f, uint32_t v) { rec(h, CmdSetStencilCompareMask{f, v}); }
void VKAPI_CALL vogl_CmdSetStencilWriteMask(VkCommandBuffer h, VkStencilFaceFlags f, uint32_t v) { rec(h, CmdSetStencilWriteMask{f, v}); }
void VKAPI_CALL vogl_CmdSetStencilReference(VkCommandBuffer h, VkStencilFaceFlags f, uint32_t v) { rec(h, CmdSetStencilReference{f, v}); }

void VKAPI_CALL vogl_CmdPushConstants(
    VkCommandBuffer h, VkPipelineLayout layout, VkShaderStageFlags stages, uint32_t offset, uint32_t size, const void* p)
{
    CmdPushConstants c;
    c.layout = vogl_from<VoglPipelineLayout>(layout);
    c.stages = stages;
    c.offset = offset;
    c.data.assign(static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + size);
    rec(h, std::move(c));
}

// ═════════════════════════════════════════════════════════════════════════════
// Копирование и очистка
// ═════════════════════════════════════════════════════════════════════════════

void VKAPI_CALL vogl_CmdCopyBuffer(VkCommandBuffer h, VkBuffer s, VkBuffer d, uint32_t n, const VkBufferCopy* r) {
    CmdCopyBuffer c;
    c.src = vogl_from<VoglBuffer>(s); c.dst = vogl_from<VoglBuffer>(d); c.regions.assign(r, r + n);
    rec(h, std::move(c));
}
void VKAPI_CALL vogl_CmdCopyImage(VkCommandBuffer h, VkImage s, VkImageLayout, VkImage d, VkImageLayout, uint32_t n, const VkImageCopy* r) {
    CmdCopyImage c;
    c.src = vogl_from<VoglImage>(s); c.dst = vogl_from<VoglImage>(d); c.regions.assign(r, r + n);
    rec(h, std::move(c));
}
void VKAPI_CALL vogl_CmdBlitImage(VkCommandBuffer h, VkImage s, VkImageLayout, VkImage d, VkImageLayout, uint32_t n, const VkImageBlit* r, VkFilter f) {
    CmdBlitImage c;
    c.src = vogl_from<VoglImage>(s); c.dst = vogl_from<VoglImage>(d); c.regions.assign(r, r + n); c.filter = f;
    rec(h, std::move(c));
}
void VKAPI_CALL vogl_CmdCopyBufferToImage(VkCommandBuffer h, VkBuffer b, VkImage i, VkImageLayout, uint32_t n, const VkBufferImageCopy* r) {
    CmdCopyBufferToImage c;
    c.buffer = vogl_from<VoglBuffer>(b); c.image = vogl_from<VoglImage>(i); c.regions.assign(r, r + n);
    rec(h, std::move(c));
}
void VKAPI_CALL vogl_CmdCopyImageToBuffer(VkCommandBuffer h, VkImage i, VkImageLayout, VkBuffer b, uint32_t n, const VkBufferImageCopy* r) {
    CmdCopyImageToBuffer c;
    c.image = vogl_from<VoglImage>(i); c.buffer = vogl_from<VoglBuffer>(b); c.regions.assign(r, r + n);
    rec(h, std::move(c));
}
void VKAPI_CALL vogl_CmdUpdateBuffer(VkCommandBuffer h, VkBuffer b, VkDeviceSize o, VkDeviceSize size, const void* p) {
    CmdUpdateBuffer c;
    c.buffer = vogl_from<VoglBuffer>(b); c.offset = o;
    c.data.assign(static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + size);
    rec(h, std::move(c));
}
void VKAPI_CALL vogl_CmdFillBuffer(VkCommandBuffer h, VkBuffer b, VkDeviceSize o, VkDeviceSize size, uint32_t data) {
    rec(h, CmdFillBuffer{vogl_from<VoglBuffer>(b), o, size, data});
}
void VKAPI_CALL vogl_CmdClearColorImage(VkCommandBuffer h, VkImage i, VkImageLayout, const VkClearColorValue* col, uint32_t n, const VkImageSubresourceRange* r) {
    CmdClearColorImage c;
    c.image = vogl_from<VoglImage>(i); c.color = *col; c.ranges.assign(r, r + n);
    rec(h, std::move(c));
}
void VKAPI_CALL vogl_CmdClearDepthStencilImage(VkCommandBuffer h, VkImage i, VkImageLayout, const VkClearDepthStencilValue* v, uint32_t n, const VkImageSubresourceRange* r) {
    CmdClearDepthStencilImage c;
    c.image = vogl_from<VoglImage>(i); c.value = *v; c.ranges.assign(r, r + n);
    rec(h, std::move(c));
}
void VKAPI_CALL vogl_CmdClearAttachments(VkCommandBuffer h, uint32_t na, const VkClearAttachment* a, uint32_t nr, const VkClearRect* r) {
    CmdClearAttachments c;
    c.attachments.assign(a, a + na); c.rects.assign(r, r + nr);
    rec(h, std::move(c));
}
void VKAPI_CALL vogl_CmdResolveImage(VkCommandBuffer h, VkImage s, VkImageLayout, VkImage d, VkImageLayout, uint32_t n, const VkImageResolve* r) {
    CmdResolveImage c;
    c.src = vogl_from<VoglImage>(s); c.dst = vogl_from<VoglImage>(d); c.regions.assign(r, r + n);
    rec(h, std::move(c));
}

// ═════════════════════════════════════════════════════════════════════════════
// Синхронизация
// ═════════════════════════════════════════════════════════════════════════════

static void fold_barriers(CmdPipelineBarrier& c, uint32_t nm, const VkMemoryBarrier* m,
                          uint32_t nb, const VkBufferMemoryBarrier* b,
                          uint32_t ni, const VkImageMemoryBarrier* i)
{
    for (uint32_t k = 0; k < nm; ++k) { c.src_access |= m[k].srcAccessMask; c.dst_access |= m[k].dstAccessMask; }
    for (uint32_t k = 0; k < nb; ++k) { c.src_access |= b[k].srcAccessMask; c.dst_access |= b[k].dstAccessMask; }
    for (uint32_t k = 0; k < ni; ++k) { c.src_access |= i[k].srcAccessMask; c.dst_access |= i[k].dstAccessMask; }
}

void VKAPI_CALL vogl_CmdPipelineBarrier(
    VkCommandBuffer h, VkPipelineStageFlags src, VkPipelineStageFlags dst, VkDependencyFlags,
    uint32_t nm, const VkMemoryBarrier* m, uint32_t nb, const VkBufferMemoryBarrier* b,
    uint32_t ni, const VkImageMemoryBarrier* i)
{
    CmdPipelineBarrier c;
    c.src_stage = src;
    c.dst_stage = dst;
    fold_barriers(c, nm, m, nb, b, ni, i);
    rec(h, c);
}

void VKAPI_CALL vogl_CmdSetEvent(VkCommandBuffer h, VkEvent e, VkPipelineStageFlags) { rec(h, CmdSetEvent{vogl_from<VoglEvent>(e)}); }
void VKAPI_CALL vogl_CmdResetEvent(VkCommandBuffer h, VkEvent e, VkPipelineStageFlags) { rec(h, CmdResetEvent{vogl_from<VoglEvent>(e)}); }
void VKAPI_CALL vogl_CmdWaitEvents(
    VkCommandBuffer h, uint32_t, const VkEvent*, VkPipelineStageFlags, VkPipelineStageFlags,
    uint32_t nm, const VkMemoryBarrier* m, uint32_t nb, const VkBufferMemoryBarrier* b,
    uint32_t ni, const VkImageMemoryBarrier* i)
{
    CmdPipelineBarrier tmp;
    fold_barriers(tmp, nm, m, nb, b, ni, i);
    rec(h, CmdWaitEvents{tmp.src_access, tmp.dst_access});
}

void VKAPI_CALL vogl_CmdExecuteCommands(VkCommandBuffer h, uint32_t n, const VkCommandBuffer* p) {
    CmdExecuteCommands c;
    for (uint32_t i = 0; i < n; ++i) c.buffers.push_back(cb_of(p[i]));
    rec(h, std::move(c));
}

// ═════════════════════════════════════════════════════════════════════════════
// Queries
// ═════════════════════════════════════════════════════════════════════════════

void VKAPI_CALL vogl_CmdBeginQuery(VkCommandBuffer h, VkQueryPool p, uint32_t q, VkQueryControlFlags f) {
    rec(h, CmdBeginQuery{vogl_from<VoglQueryPool>(p), q, f});
}
void VKAPI_CALL vogl_CmdEndQuery(VkCommandBuffer h, VkQueryPool p, uint32_t q) {
    rec(h, CmdEndQuery{vogl_from<VoglQueryPool>(p), q});
}
void VKAPI_CALL vogl_CmdResetQueryPool(VkCommandBuffer h, VkQueryPool p, uint32_t first, uint32_t count) {
    rec(h, CmdResetQueryPool{vogl_from<VoglQueryPool>(p), first, count});
}
void VKAPI_CALL vogl_CmdWriteTimestamp(VkCommandBuffer h, VkPipelineStageFlagBits, VkQueryPool p, uint32_t q) {
    rec(h, CmdWriteTimestamp{vogl_from<VoglQueryPool>(p), q});
}
void VKAPI_CALL vogl_CmdCopyQueryPoolResults(
    VkCommandBuffer h, VkQueryPool p, uint32_t first, uint32_t count, VkBuffer dst,
    VkDeviceSize off, VkDeviceSize stride, VkQueryResultFlags flags)
{
    CmdCopyQueryPoolResults c;
    c.pool = vogl_from<VoglQueryPool>(p); c.first = first; c.count = count;
    c.buffer = vogl_from<VoglBuffer>(dst); c.offset = off; c.stride = stride; c.flags = flags;
    rec(h, std::move(c));
}
