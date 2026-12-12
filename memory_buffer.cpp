// ─────────────────────────────────────────────────────────────────────────────
// memory_buffer.cpp — VkDeviceMemory, VkBuffer, VkBufferView
//
// VkDeviceMemory = один GL buffer (glNamedBufferStorage).  Для host-visible
// типов буфер создаётся с MAP_PERSISTENT|MAP_COHERENT и отображается один раз
// при выделении: vkMapMemory просто возвращает указатель внутрь этого
// отображения.  Данные, записанные CPU, немедленно видны GL; результаты GL
// (copy/compute) видны CPU после ожидания fence.
// VkBuffer = диапазон внутри GL-буфера памяти.
// ─────────────────────────────────────────────────────────────────────────────

#include "gl_context.hpp"
#include "formats.hpp"


// Создаёт GL-буфер памяти (под GL scope). Для host-visible типов буфер сразу
// отображается persistent+coherent.
static VkResult ensure_gl_buffer(VoglMemory* mem) {
    if (mem->buf) return VK_SUCCESS;
    const bool host = (mem->props & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0;
    GLbitfield storage = GL_DYNAMIC_STORAGE_BIT;
    GLbitfield map_flags = 0;
    if (host) {
        map_flags = GL_MAP_READ_BIT | GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
        storage |= map_flags | GL_CLIENT_STORAGE_BIT;
    }
    vogl_gl_check("ensure_gl_buffer (до)");
    glCreateBuffers(1, &mem->buf);
    glNamedBufferStorage(mem->buf, static_cast<GLsizeiptr>(mem->size), nullptr, storage);
    const GLenum err = glGetError();
    if (err != GL_NO_ERROR) {
        vogl_log_warn("glNamedBufferStorage(%llu) не удался: 0x%x",
                      static_cast<unsigned long long>(mem->size), err);
        glDeleteBuffers(1, &mem->buf);
        mem->buf = 0;
        return err == GL_OUT_OF_MEMORY ? VK_ERROR_OUT_OF_DEVICE_MEMORY : VK_ERROR_INITIALIZATION_FAILED;
    }
    if (host) {
        mem->map_base = static_cast<uint8_t*>(
            glMapNamedBufferRange(mem->buf, 0, static_cast<GLsizeiptr>(mem->size), map_flags));
        if (!mem->map_base) {
            vogl_log_warn("glMapNamedBufferRange не удался");
            glDeleteBuffers(1, &mem->buf);
            mem->buf = 0;
            return VK_ERROR_MEMORY_MAP_FAILED;
        }
    }
    return VK_SUCCESS;
}

VkResult VKAPI_CALL vogl_AllocateMemory(
    VkDevice device, const VkMemoryAllocateInfo* pInfo,
    const VkAllocationCallbacks*, VkDeviceMemory* pMemory)
{
    vogl_log_call(__func__);
    if (!device || !pInfo || !pMemory) return VK_ERROR_INITIALIZATION_FAILED;
    auto* dev = vogl_from<VoglDevice>(device);
    const auto& mp = dev->physical->memory;
    if (pInfo->memoryTypeIndex >= mp.memoryTypeCount || pInfo->allocationSize == 0)
        return VK_ERROR_OUT_OF_DEVICE_MEMORY;

    VoglGLScope scope(dev);
    if (!scope.ok()) return VK_ERROR_DEVICE_LOST;

    auto* mem = new (std::nothrow) VoglMemory();
    if (!mem) return VK_ERROR_OUT_OF_HOST_MEMORY;
    mem->dev = dev;
    mem->size = pInfo->allocationSize;
    mem->type_index = pInfo->memoryTypeIndex;
    mem->props = mp.memoryTypes[pInfo->memoryTypeIndex].propertyFlags;

    const bool host = (mem->props & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0;
    // Host-visible память нужна сразу (vkMapMemory). DEVICE_LOCAL-память чаще
    // используется только для изображений — GL-буфер для неё создаётся лениво,
    // при первой привязке VkBuffer (см. vogl_BindBufferMemory).
    if (host) {
        const VkResult r = ensure_gl_buffer(mem);
        if (r != VK_SUCCESS) { delete mem; return r; }
    }
    *pMemory = vogl_to<VkDeviceMemory>(mem);
    vogl_log_debug("AllocateMemory: %llu байт, type %u -> GL buffer %u",
                   static_cast<unsigned long long>(mem->size), mem->type_index, mem->buf);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_FreeMemory(VkDevice device, VkDeviceMemory memory, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    if (!device || !memory) return;
    auto* dev = vogl_from<VoglDevice>(device);
    auto* mem = vogl_from<VoglMemory>(memory);
    {
        VoglGLScope scope(dev);
        if (scope.ok() && mem->buf) {
            if (mem->map_base) glUnmapNamedBuffer(mem->buf);
            glDeleteBuffers(1, &mem->buf);
        }
    }
    delete mem;
}

VkResult VKAPI_CALL vogl_MapMemory(
    VkDevice, VkDeviceMemory memory, VkDeviceSize offset, VkDeviceSize size,
    VkMemoryMapFlags, void** ppData)
{
    vogl_log_call(__func__);
    if (!memory || !ppData) return VK_ERROR_MEMORY_MAP_FAILED;
    auto* mem = vogl_from<VoglMemory>(memory);
    *ppData = nullptr;
    if (!mem->map_base || mem->mapped) return VK_ERROR_MEMORY_MAP_FAILED;
    if (offset >= mem->size) return VK_ERROR_MEMORY_MAP_FAILED;
    const VkDeviceSize remaining = mem->size - offset;
    if (size != VK_WHOLE_SIZE && (size == 0 || size > remaining)) return VK_ERROR_MEMORY_MAP_FAILED;
    mem->mapped = true;
    *ppData = mem->map_base + offset;
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_UnmapMemory(VkDevice, VkDeviceMemory memory) {
    vogl_log_call(__func__);
    if (!memory) return;
    vogl_from<VoglMemory>(memory)->mapped = false;
}

VkResult VKAPI_CALL vogl_FlushMappedMemoryRanges(VkDevice, uint32_t, const VkMappedMemoryRange*) {
    vogl_log_call(__func__);
    return VK_SUCCESS;   // память когерентна (GL_MAP_COHERENT_BIT)
}

VkResult VKAPI_CALL vogl_InvalidateMappedMemoryRanges(VkDevice, uint32_t, const VkMappedMemoryRange*) {
    vogl_log_call(__func__);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_GetDeviceMemoryCommitment(VkDevice, VkDeviceMemory memory, VkDeviceSize* p) {
    vogl_log_call(__func__);
    if (p) *p = memory ? vogl_from<VoglMemory>(memory)->size : 0;
}

// ─────────────────────────────────────────────────────────────────────────────
// Buffer
// ─────────────────────────────────────────────────────────────────────────────

VkResult VKAPI_CALL vogl_CreateBuffer(
    VkDevice device, const VkBufferCreateInfo* pInfo,
    const VkAllocationCallbacks*, VkBuffer* pBuffer)
{
    vogl_log_call(__func__);
    if (!device || !pInfo || !pBuffer) return VK_ERROR_INITIALIZATION_FAILED;
    if (pInfo->flags & (VK_BUFFER_CREATE_SPARSE_BINDING_BIT | VK_BUFFER_CREATE_SPARSE_RESIDENCY_BIT |
                        VK_BUFFER_CREATE_SPARSE_ALIASED_BIT))
        return VK_ERROR_FEATURE_NOT_PRESENT;
    if (pInfo->size == 0) return VK_ERROR_INITIALIZATION_FAILED;
    auto* buf = new (std::nothrow) VoglBuffer();
    if (!buf) return VK_ERROR_OUT_OF_HOST_MEMORY;
    buf->dev = vogl_from<VoglDevice>(device);
    buf->size = pInfo->size;
    buf->usage = pInfo->usage;
    buf->flags = pInfo->flags;
    *pBuffer = vogl_to<VkBuffer>(buf);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_DestroyBuffer(VkDevice, VkBuffer buffer, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    delete vogl_from<VoglBuffer>(buffer);
}

void VKAPI_CALL vogl_GetBufferMemoryRequirements(VkDevice device, VkBuffer buffer, VkMemoryRequirements* p) {
    vogl_log_call(__func__);
    if (!device || !buffer || !p) return;
    auto* buf = vogl_from<VoglBuffer>(buffer);
    const auto& caps = vogl_from<VoglDevice>(device)->physical->caps;
    VkDeviceSize align = 256;
    align = std::max<VkDeviceSize>(align, static_cast<VkDeviceSize>(caps.ubo_align));
    align = std::max<VkDeviceSize>(align, static_cast<VkDeviceSize>(caps.ssbo_align));
    align = std::max<VkDeviceSize>(align, static_cast<VkDeviceSize>(caps.tbo_align));
    p->size = vogl_align_up(buf->size, 4);
    p->alignment = align;
    p->memoryTypeBits = 0xF;     // все четыре типа памяти допустимы
}

VkResult VKAPI_CALL vogl_BindBufferMemory(
    VkDevice device, VkBuffer buffer, VkDeviceMemory memory, VkDeviceSize offset)
{
    vogl_log_call(__func__);
    if (!device || !buffer || !memory) return VK_ERROR_INITIALIZATION_FAILED;
    auto* buf = vogl_from<VoglBuffer>(buffer);
    auto* mem = vogl_from<VoglMemory>(memory);
    if (offset > mem->size || buf->size > mem->size - offset) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    if (!mem->buf) {
        VoglGLScope scope(vogl_from<VoglDevice>(device));
        if (!scope.ok()) return VK_ERROR_DEVICE_LOST;
        const VkResult r = ensure_gl_buffer(mem);
        if (r != VK_SUCCESS) return r;
    }
    buf->mem = mem;
    buf->offset = offset;
    return VK_SUCCESS;
}

// ─────────────────────────────────────────────────────────────────────────────
// Buffer view (texel buffer)
// ─────────────────────────────────────────────────────────────────────────────

VkResult VKAPI_CALL vogl_CreateBufferView(
    VkDevice device, const VkBufferViewCreateInfo* pInfo,
    const VkAllocationCallbacks*, VkBufferView* pView)
{
    vogl_log_call(__func__);
    if (!device || !pInfo || !pView) return VK_ERROR_INITIALIZATION_FAILED;
    auto* dev = vogl_from<VoglDevice>(device);
    auto* buf = vogl_from<VoglBuffer>(pInfo->buffer);
    const VoglFormatInfo* fi = vogl_format_info(pInfo->format);
    if (!fi || !(fi->flags & FMT_TEXBUF)) return VK_ERROR_FORMAT_NOT_SUPPORTED;
    if (!buf->mem) {
        vogl_log_warn("CreateBufferView: буфер не привязан к памяти");
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    auto* view = new (std::nothrow) VoglBufferView();
    if (!view) return VK_ERROR_OUT_OF_HOST_MEMORY;
    view->buffer = buf;
    view->format = pInfo->format;
    view->offset = pInfo->offset;
    view->range = pInfo->range == VK_WHOLE_SIZE ? buf->size - pInfo->offset : pInfo->range;
    view->internal = fi->internal;

    VoglGLScope scope(dev);
    if (!scope.ok()) { delete view; return VK_ERROR_DEVICE_LOST; }
    glCreateTextures(GL_TEXTURE_BUFFER, 1, &view->tex);
    glTextureBufferRange(view->tex, fi->internal, buf->gl(),
                         static_cast<GLintptr>(buf->offset + view->offset),
                         static_cast<GLsizeiptr>(view->range));
    vogl_gl_check("CreateBufferView");
    *pView = vogl_to<VkBufferView>(view);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_DestroyBufferView(VkDevice device, VkBufferView view, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    if (!device || !view) return;
    auto* v = vogl_from<VoglBufferView>(view);
    VoglGLScope scope(vogl_from<VoglDevice>(device));
    if (scope.ok() && v->tex) glDeleteTextures(1, &v->tex);
    delete v;
}
