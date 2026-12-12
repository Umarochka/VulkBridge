// ─────────────────────────────────────────────────────────────────────────────
// sync.cpp — VkFence, VkSemaphore, VkEvent, VkQueryPool, vkQueueSubmit.
//
// Модель выполнения: vkQueueSubmit синхронно воспроизводит команды в GL (они
// попадают в очередь GL-драйвера и исполняются GPU асинхронно). GL-контекст
// один и упорядочен, поэтому семафоры между submit’ами сводятся к порядку
// команд; VkFence реализован через GL sync object (glFenceSync).
// ─────────────────────────────────────────────────────────────────────────────

#include "gl_context.hpp"
#include "cmd_exec.hpp"
#include <chrono>
#include <thread>

// ═════════════════════════════════════════════════════════════════════════════
// Fence
// ═════════════════════════════════════════════════════════════════════════════

VkResult VKAPI_CALL vogl_CreateFence(
    VkDevice device, const VkFenceCreateInfo* pInfo, const VkAllocationCallbacks*, VkFence* pFence)
{
    vogl_log_call(__func__);
    if (!device || !pInfo || !pFence) return VK_ERROR_INITIALIZATION_FAILED;
    auto* f = new (std::nothrow) VoglFence();
    if (!f) return VK_ERROR_OUT_OF_HOST_MEMORY;
    f->signaled = (pInfo->flags & VK_FENCE_CREATE_SIGNALED_BIT) != 0;
    *pFence = vogl_to<VkFence>(f);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_DestroyFence(VkDevice device, VkFence fence, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    if (!fence) return;
    auto* f = vogl_from<VoglFence>(fence);
    if (f->sync) {
        VoglGLScope scope(vogl_from<VoglDevice>(device));
        if (scope.ok()) glDeleteSync(f->sync);
    }
    delete f;
}

VkResult VKAPI_CALL vogl_ResetFences(VkDevice device, uint32_t count, const VkFence* pFences) {
    vogl_log_call(__func__);
    auto* dev = vogl_from<VoglDevice>(device);
    VoglGLScope scope(dev);
    for (uint32_t i = 0; i < count; ++i) {
        auto* f = vogl_from<VoglFence>(pFences[i]);
        std::lock_guard<std::mutex> lk(f->m);
        if (f->sync && scope.ok()) glDeleteSync(f->sync);
        f->sync = nullptr;
        f->signaled = false;
        f->submitted = false;
    }
    return VK_SUCCESS;
}

// Проверка fence; при необходимости ждёт до timeout_ns в GL (порядок
// блокировок: сначала GL scope, потом мьютекс fence — как в vkQueueSubmit).
static bool poll_fence(VoglDevice* dev, VoglFence* f, uint64_t timeout_ns) {
    {
        std::lock_guard<std::mutex> lk(f->m);
        if (f->signaled) return true;
        if (!f->submitted) return false;
    }
    VoglGLScope scope(dev);
    if (!scope.ok()) return false;
    std::lock_guard<std::mutex> lk(f->m);
    if (f->signaled) return true;
    if (!f->sync) return false;
    const GLenum r = glClientWaitSync(f->sync, GL_SYNC_FLUSH_COMMANDS_BIT, timeout_ns);
    if (r == GL_ALREADY_SIGNALED || r == GL_CONDITION_SATISFIED) {
        glDeleteSync(f->sync);
        f->sync = nullptr;
        f->signaled = true;
        return true;
    }
    return false;
}

VkResult VKAPI_CALL vogl_GetFenceStatus(VkDevice device, VkFence fence) {
    vogl_log_call(__func__);
    return poll_fence(vogl_from<VoglDevice>(device), vogl_from<VoglFence>(fence), 0) ? VK_SUCCESS : VK_NOT_READY;
}

VkResult VKAPI_CALL vogl_WaitForFences(
    VkDevice device, uint32_t count, const VkFence* pFences, VkBool32 waitAll, uint64_t timeout)
{
    vogl_log_call(__func__);
    auto* dev = vogl_from<VoglDevice>(device);
    using clock = std::chrono::steady_clock;
    const auto start = clock::now();
    const bool infinite = timeout == UINT64_MAX;

    for (;;) {
        uint32_t signaled = 0;
        VoglFence* pending = nullptr;
        for (uint32_t i = 0; i < count; ++i) {
            auto* f = vogl_from<VoglFence>(pFences[i]);
            if (poll_fence(dev, f, 0)) ++signaled;
            else if (!pending) pending = f;
        }
        if (count == 0 || (waitAll ? signaled == count : signaled > 0)) return VK_SUCCESS;
        if (timeout == 0) return VK_TIMEOUT;

        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(clock::now() - start).count();
        if (!infinite && static_cast<uint64_t>(elapsed) >= timeout) return VK_TIMEOUT;

        // Блокируемся в GL на короткий интервал, иначе спим.
        bool submitted = false;
        if (pending) {
            std::lock_guard<std::mutex> lk(pending->m);
            submitted = pending->submitted;
        }
        if (submitted) poll_fence(dev, pending, 500000);   // 0.5 мс
        else std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
}

// ═════════════════════════════════════════════════════════════════════════════
// Semaphore / Event
// ═════════════════════════════════════════════════════════════════════════════

VkResult VKAPI_CALL vogl_CreateSemaphore(
    VkDevice, const VkSemaphoreCreateInfo*, const VkAllocationCallbacks*, VkSemaphore* p)
{
    vogl_log_call(__func__);
    if (!p) return VK_ERROR_INITIALIZATION_FAILED;
    *p = vogl_to<VkSemaphore>(new (std::nothrow) VoglSemaphore());
    return *p ? VK_SUCCESS : VK_ERROR_OUT_OF_HOST_MEMORY;
}
void VKAPI_CALL vogl_DestroySemaphore(VkDevice, VkSemaphore s, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    delete vogl_from<VoglSemaphore>(s);
}

VkResult VKAPI_CALL vogl_CreateEvent(
    VkDevice, const VkEventCreateInfo*, const VkAllocationCallbacks*, VkEvent* p)
{
    vogl_log_call(__func__);
    if (!p) return VK_ERROR_INITIALIZATION_FAILED;
    *p = vogl_to<VkEvent>(new (std::nothrow) VoglEvent());
    return *p ? VK_SUCCESS : VK_ERROR_OUT_OF_HOST_MEMORY;
}
void VKAPI_CALL vogl_DestroyEvent(VkDevice, VkEvent e, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    delete vogl_from<VoglEvent>(e);
}
VkResult VKAPI_CALL vogl_GetEventStatus(VkDevice, VkEvent e) {
    return vogl_from<VoglEvent>(e)->set.load() ? VK_EVENT_SET : VK_EVENT_RESET;
}
VkResult VKAPI_CALL vogl_SetEvent(VkDevice, VkEvent e) { vogl_from<VoglEvent>(e)->set.store(true); return VK_SUCCESS; }
VkResult VKAPI_CALL vogl_ResetEvent(VkDevice, VkEvent e) { vogl_from<VoglEvent>(e)->set.store(false); return VK_SUCCESS; }

// ═════════════════════════════════════════════════════════════════════════════
// Query pool
// ═════════════════════════════════════════════════════════════════════════════

VkResult VKAPI_CALL vogl_CreateQueryPool(
    VkDevice, const VkQueryPoolCreateInfo* pInfo, const VkAllocationCallbacks*, VkQueryPool* pPool)
{
    vogl_log_call(__func__);
    if (!pInfo || !pPool) return VK_ERROR_INITIALIZATION_FAILED;
    if (pInfo->queryType == VK_QUERY_TYPE_PIPELINE_STATISTICS) return VK_ERROR_FEATURE_NOT_PRESENT;
    auto* p = new (std::nothrow) VoglQueryPool();
    if (!p) return VK_ERROR_OUT_OF_HOST_MEMORY;
    p->type = pInfo->queryType;
    p->count = pInfo->queryCount;
    p->ids.assign(p->count, 0);
    p->issued.assign(p->count, 0);
    p->targets.assign(p->count, 0);
    *pPool = vogl_to<VkQueryPool>(p);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_DestroyQueryPool(VkDevice device, VkQueryPool pool, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    if (!pool) return;
    auto* p = vogl_from<VoglQueryPool>(pool);
    {
        VoglGLScope scope(vogl_from<VoglDevice>(device));
        if (scope.ok())
            for (GLuint id : p->ids) if (id) glDeleteQueries(1, &id);
    }
    delete p;
}

VkResult VKAPI_CALL vogl_GetQueryPoolResults(
    VkDevice device, VkQueryPool pool, uint32_t first, uint32_t count, size_t dataSize,
    void* pData, VkDeviceSize stride, VkQueryResultFlags flags)
{
    vogl_log_call(__func__);
    auto* p = vogl_from<VoglQueryPool>(pool);
    VoglGLScope scope(vogl_from<VoglDevice>(device));
    if (!scope.ok()) return VK_ERROR_DEVICE_LOST;
    const bool is64 = (flags & VK_QUERY_RESULT_64_BIT) != 0;
    const bool avail = (flags & VK_QUERY_RESULT_WITH_AVAILABILITY_BIT) != 0;
    const bool wait = (flags & VK_QUERY_RESULT_WAIT_BIT) != 0;
    VkResult result = VK_SUCCESS;
    for (uint32_t i = 0; i < count; ++i) {
        uint64_t v = 0;
        const bool ready = vogl_query_result(p, first + i, wait, &v);
        uint8_t* dst = static_cast<uint8_t*>(pData) + static_cast<size_t>(i) * stride;
        const size_t item = is64 ? 8 : 4;
        if (static_cast<size_t>(dst - static_cast<uint8_t*>(pData)) + item * (avail ? 2 : 1) > dataSize) break;
        if (!ready) result = VK_NOT_READY;
        if (ready || (flags & VK_QUERY_RESULT_PARTIAL_BIT)) {
            if (is64) std::memcpy(dst, &v, 8);
            else { const uint32_t v32 = static_cast<uint32_t>(v); std::memcpy(dst, &v32, 4); }
        }
        if (avail) {
            const uint64_t a = ready ? 1 : 0;
            if (is64) std::memcpy(dst + 8, &a, 8);
            else { const uint32_t a32 = static_cast<uint32_t>(a); std::memcpy(dst + 4, &a32, 4); }
        }
    }
    return result;
}

// ═════════════════════════════════════════════════════════════════════════════
// Queue
// ═════════════════════════════════════════════════════════════════════════════

VkResult VKAPI_CALL vogl_QueueSubmit(VkQueue queue, uint32_t count, const VkSubmitInfo* pSubmits, VkFence fence) {
    vogl_log_call(__func__);
    if (!queue) return VK_ERROR_INITIALIZATION_FAILED;
    VoglDevice* dev = vogl_from<VoglQueue>(queue)->device;
    VoglGLScope scope(dev);
    if (!scope.ok()) return VK_ERROR_DEVICE_LOST;

    for (uint32_t s = 0; s < count; ++s) {
        const VkSubmitInfo& si = pSubmits[s];
        for (uint32_t w = 0; w < si.waitSemaphoreCount; ++w)
            vogl_from<VoglSemaphore>(si.pWaitSemaphores[w])->signaled.store(false);
        for (uint32_t c = 0; c < si.commandBufferCount; ++c) {
            auto* cb = vogl_from<VoglCommandBuffer>(si.pCommandBuffers[c]);
            if (!cb->executable) {
                vogl_log_warn("QueueSubmit: командный буфер не в состоянии executable");
                continue;
            }
            vogl_execute_command_buffer(dev, cb);
        }
        for (uint32_t w = 0; w < si.signalSemaphoreCount; ++w)
            vogl_from<VoglSemaphore>(si.pSignalSemaphores[w])->signaled.store(true);
    }

    if (fence) {
        auto* f = vogl_from<VoglFence>(fence);
        GLsync sync = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        glFlush();
        std::lock_guard<std::mutex> lk(f->m);
        if (f->sync) glDeleteSync(f->sync);
        f->sync = sync;
        f->submitted = true;
        f->signaled = false;
    } else {
        glFlush();
    }
    return VK_SUCCESS;
}

VkResult VKAPI_CALL vogl_QueueWaitIdle(VkQueue queue) {
    vogl_log_call(__func__);
    if (!queue) return VK_ERROR_INITIALIZATION_FAILED;
    VoglGLScope scope(vogl_from<VoglQueue>(queue)->device);
    if (!scope.ok()) return VK_ERROR_DEVICE_LOST;
    glFinish();
    return VK_SUCCESS;
}

VkResult VKAPI_CALL vogl_DeviceWaitIdle(VkDevice device) {
    vogl_log_call(__func__);
    if (!device) return VK_ERROR_INITIALIZATION_FAILED;
    VoglGLScope scope(vogl_from<VoglDevice>(device));
    if (!scope.ok()) return VK_ERROR_DEVICE_LOST;
    glFinish();
    return VK_SUCCESS;
}

VkResult VKAPI_CALL vogl_QueueBindSparse(VkQueue, uint32_t, const VkBindSparseInfo*, VkFence) {
    vogl_log_call(__func__);
    return VK_ERROR_FEATURE_NOT_PRESENT;
}
