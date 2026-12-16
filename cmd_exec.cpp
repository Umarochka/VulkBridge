// ─────────────────────────────────────────────────────────────────────────────
// cmd_exec.cpp — выполнение записанных команд через OpenGL.
//
// Исполнитель хранит «текущее» состояние Vulkan (pipeline, дескрипторы,
// вершинные буферы, динамическое состояние, render pass) и перед каждым draw/
// dispatch переносит его в GL с минимумом лишних вызовов.
//
// Семантические соответствия (см. также gl_context.cpp):
//   * глубина [0,1] — glClipControl(LOWER_LEFT, ZERO_TO_ONE);
//   * Y не переворачивается: строка 0 текстуры соответствует NDC y = -1 и в
//     Vulkan, и в GL, поэтому содержимое текстур совпадает; порядок обхода
//     граней инвертируется при создании pipeline (см. pipeline.cpp);
//   * presentation переворачивает картинку при blit в окно (wsi.cpp).
// ─────────────────────────────────────────────────────────────────────────────

#include "cmd_exec.hpp"
#include "gl_context.hpp"
#include "formats.hpp"

namespace {

// Динамическая загрузка: glPolygonOffsetClamp не всегда экспортируется
// как обычный символ GL-библиотеки.
using PolygonOffsetClampProc = void (APIENTRY *)(GLfloat, GLfloat, GLfloat);

PolygonOffsetClampProc polygon_offset_clamp_proc() {
    static const auto proc = []() -> PolygonOffsetClampProc {
        auto p = glXGetProcAddressARB(
            reinterpret_cast<const GLubyte*>("glPolygonOffsetClamp"));
        if (!p) {
            p = glXGetProcAddressARB(
                reinterpret_cast<const GLubyte*>("glPolygonOffsetClampEXT"));
        }
        return reinterpret_cast<PolygonOffsetClampProc>(p);
    }();
    return proc;
}

// ─── Вспомогательные функции ────────────────────────────────────────────────

struct Box { int x, y, z, w, h, d; };

Box box_for(const VoglImage* im, VkOffset3D off, VkExtent3D ext, uint32_t layer, uint32_t layers) {
    const int w = static_cast<int>(ext.width), h = static_cast<int>(ext.height), d = static_cast<int>(ext.depth);
    switch (im->target) {
    case GL_TEXTURE_1D:
        return {off.x, 0, 0, w, 1, 1};
    case GL_TEXTURE_1D_ARRAY:
        return {off.x, static_cast<int>(layer), 0, w, static_cast<int>(layers), 1};
    case GL_TEXTURE_2D:
    case GL_TEXTURE_2D_MULTISAMPLE:
        return {off.x, off.y, 0, w, h, 1};
    case GL_TEXTURE_2D_ARRAY:
    case GL_TEXTURE_2D_MULTISAMPLE_ARRAY:
        return {off.x, off.y, static_cast<int>(layer), w, h, static_cast<int>(layers)};
    default: // 3D
        return {off.x, off.y, off.z, w, h, d};
    }
}

bool is_layered_target(GLenum t) {
    return t == GL_TEXTURE_2D_ARRAY || t == GL_TEXTURE_3D || t == GL_TEXTURE_1D_ARRAY ||
           t == GL_TEXTURE_2D_MULTISAMPLE_ARRAY;
}

void transfer_format(const VoglFormatInfo* fi, VkImageAspectFlags aspect, GLenum* format, GLenum* type) {
    if ((fi->flags & FMT_DEPTH) && (fi->flags & FMT_STENCIL)) {
        if (aspect == VK_IMAGE_ASPECT_STENCIL_BIT) { *format = GL_STENCIL_INDEX; *type = GL_UNSIGNED_BYTE; return; }
        if (aspect == VK_IMAGE_ASPECT_DEPTH_BIT) {
            *format = GL_DEPTH_COMPONENT;
            *type = fi->vk == VK_FORMAT_D32_SFLOAT_S8_UINT ? GL_FLOAT : GL_UNSIGNED_INT;
            return;
        }
    }
    *format = fi->format;
    *type = fi->type;
}

enum class ClearClass { Float, Sint, Uint };
ClearClass clear_class(const VoglFormatInfo* fi) {
    if (fi->flags & FMT_INT) return (fi->flags & FMT_SIGNED) ? ClearClass::Sint : ClearClass::Uint;
    return ClearClass::Float;
}

GLbitfield barrier_bits(VkAccessFlags dst) {
    GLbitfield b = 0;
    if (dst & VK_ACCESS_INDIRECT_COMMAND_READ_BIT)  b |= GL_COMMAND_BARRIER_BIT;
    if (dst & VK_ACCESS_INDEX_READ_BIT)             b |= GL_ELEMENT_ARRAY_BARRIER_BIT;
    if (dst & VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT)  b |= GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT;
    if (dst & VK_ACCESS_UNIFORM_READ_BIT)           b |= GL_UNIFORM_BARRIER_BIT;
    if (dst & (VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_INPUT_ATTACHMENT_READ_BIT))
        b |= GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT |
             GL_SHADER_STORAGE_BARRIER_BIT | GL_UNIFORM_BARRIER_BIT | GL_ATOMIC_COUNTER_BARRIER_BIT;
    if (dst & (VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
               VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT))
        b |= GL_FRAMEBUFFER_BARRIER_BIT;
    if (dst & (VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT))
        b |= GL_BUFFER_UPDATE_BARRIER_BIT | GL_TEXTURE_UPDATE_BARRIER_BIT | GL_PIXEL_BUFFER_BARRIER_BIT;
    if (dst & (VK_ACCESS_HOST_READ_BIT | VK_ACCESS_HOST_WRITE_BIT))
        b |= GL_CLIENT_MAPPED_BUFFER_BARRIER_BIT;
    if (dst & (VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT))
        b |= GL_ALL_BARRIER_BITS;
    return b;
}

// ─── Исполнитель ────────────────────────────────────────────────────────────

class Executor {
public:
    explicit Executor(VoglDevice* dev) : dev_(dev), caps_(dev->physical->caps) {
        for (auto& s : gsets_) s = {};
        for (auto& s : csets_) s = {};
        std::memset(pc_, 0, sizeof(pc_));
        dyn_viewports_.push_back({0, 0, 1, 1, 0, 1});
        dyn_scissors_.push_back({{0, 0}, {1, 1}});
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    void run(const VoglCommandBuffer* cb) {
        for (const VoglCmd& c : cb->cmds)
            std::visit([this](const auto& cmd) { (*this)(cmd); }, c);
    }

    // ── Render pass ─────────────────────────────────────────────────────
    void operator()(const CmdBeginRenderPass& c) {
        rp_ = c.rp; fb_ = c.fb; subpass_ = 0; area_ = c.area;
        ensure_fbo(fb_);
        glBindFramebuffer(GL_FRAMEBUFFER, fb_->fbo);

        // Все цветовые вложения как draw buffers — для glClearNamedFramebuffer*.
        GLenum all[8];
        int n = 0;
        for (size_t i = 0; i < fb_->views.size() && n < 8; ++i)
            if (fb_->color_index[i] >= 0) all[n++] = fb_->gl_attachment[i];
        if (n > 0) glNamedFramebufferDrawBuffers(fb_->fbo, n, all);
        else glNamedFramebufferDrawBuffer(fb_->fbo, GL_NONE);

        begin_clear_state(true);
        for (size_t i = 0; i < rp_->attachments.size() && i < fb_->views.size(); ++i) {
            const VoglAttachmentDesc& ad = rp_->attachments[i];
            const VoglImageView* v = fb_->views[i];
            const VoglFormatInfo* fi = v->fi;
            VkClearValue cv{};
            if (i < c.clears.size()) cv = c.clears[i];
            if (fb_->color_index[i] >= 0) {
                if (ad.load_op != VK_ATTACHMENT_LOAD_OP_CLEAR) continue;
                const GLint k = fb_->color_index[i];
                switch (clear_class(fi)) {
                case ClearClass::Float: glClearNamedFramebufferfv(fb_->fbo, GL_COLOR, k, cv.color.float32); break;
                case ClearClass::Sint:  glClearNamedFramebufferiv(fb_->fbo, GL_COLOR, k, cv.color.int32); break;
                case ClearClass::Uint:  glClearNamedFramebufferuiv(fb_->fbo, GL_COLOR, k, cv.color.uint32); break;
                }
            } else {
                const bool has_d = (fi->flags & FMT_DEPTH) != 0, has_s = (fi->flags & FMT_STENCIL) != 0;
                const bool cd = has_d && ad.load_op == VK_ATTACHMENT_LOAD_OP_CLEAR;
                const bool cs = has_s && ad.stencil_load_op == VK_ATTACHMENT_LOAD_OP_CLEAR;
                const GLfloat depth = cv.depthStencil.depth;
                const GLint stencil = static_cast<GLint>(cv.depthStencil.stencil);
                if (cd && cs) glClearNamedFramebufferfi(fb_->fbo, GL_DEPTH_STENCIL, 0, depth, stencil);
                else if (cd)  glClearNamedFramebufferfv(fb_->fbo, GL_DEPTH, 0, &depth);
                else if (cs)  glClearNamedFramebufferiv(fb_->fbo, GL_STENCIL, 0, &stencil);
            }
        }
        end_clear_state();
        apply_subpass();
        vp_dirty_ = sc_dirty_ = true;
    }

    void operator()(const CmdNextSubpass&) {
        if (!rp_) return;
        resolve_subpass();
        if (subpass_ + 1 < rp_->subpasses.size()) ++subpass_;
        apply_subpass();
    }

    void operator()(const CmdEndRenderPass&) {
        if (!rp_) return;
        resolve_subpass();
        rp_ = nullptr; fb_ = nullptr;
    }

    // ── Привязки ────────────────────────────────────────────────────────
    void operator()(const CmdBindPipeline& c) {
        if (c.point == VK_PIPELINE_BIND_POINT_GRAPHICS) {
            gfx_ = c.pipeline;
            gsets_dirty_ = true;
            vp_dirty_ = sc_dirty_ = true;
            pc_dirty_ = true;
            vb_dirty_ = ~0u;
            ib_dirty_ = true;
        } else {
            comp_ = c.pipeline;
            csets_dirty_ = true;
            pc_dirty_ = true;
        }
    }

    void operator()(const CmdBindDescriptorSets& c) {
        SetBind* arr = c.point == VK_PIPELINE_BIND_POINT_GRAPHICS ? gsets_ : csets_;
        size_t dyn_pos = 0;
        for (size_t i = 0; i < c.sets.size(); ++i) {
            const size_t s = c.first_set + i;
            if (s >= 8) break;
            arr[s].set = c.sets[i];
            arr[s].dyn.clear();
            const uint32_t n = c.sets[i] ? c.sets[i]->layout->dynamic_count : 0;
            for (uint32_t k = 0; k < n && dyn_pos < c.dynamic_offsets.size(); ++k)
                arr[s].dyn.push_back(c.dynamic_offsets[dyn_pos++]);
        }
        (c.point == VK_PIPELINE_BIND_POINT_GRAPHICS ? gsets_dirty_ : csets_dirty_) = true;
    }

    void operator()(const CmdBindVertexBuffers& c) {
        for (size_t i = 0; i < c.buffers.size(); ++i) {
            const size_t b = c.first + i;
            if (b >= 32) break;
            vb_[b] = {c.buffers[i], c.offsets[i]};
            vb_dirty_ |= 1u << b;
        }
    }

    void operator()(const CmdBindIndexBuffer& c) {
        ib_ = c.buffer; ib_off_ = c.offset; ib_type_ = c.type; ib_dirty_ = true;
    }

    // ── Draw / Dispatch ─────────────────────────────────────────────────
    void operator()(const CmdDraw& c) {
        if (!prepare_draw()) return;
        set_base_instance(c.first_instance);
        glDrawArraysInstancedBaseInstance(gfx_->fs.topology, static_cast<GLint>(c.first_vertex),
                                          static_cast<GLsizei>(c.vertex_count),
                                          static_cast<GLsizei>(c.instance_count), c.first_instance);
    }

    void operator()(const CmdDrawIndexed& c) {
        if (!prepare_draw()) return;
        if (!ib_ || !ib_->mem) { vogl_log_warn("DrawIndexed без index buffer"); return; }
        const bool u16 = ib_type_ == VK_INDEX_TYPE_UINT16;
        const GLenum type = u16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;
        const uintptr_t off = static_cast<uintptr_t>(ib_->offset + ib_off_) + static_cast<uintptr_t>(c.first_index) * (u16 ? 2 : 4);
        set_base_instance(c.first_instance);
        glDrawElementsInstancedBaseVertexBaseInstance(
            gfx_->fs.topology, static_cast<GLsizei>(c.index_count), type,
            reinterpret_cast<const void*>(off),
            static_cast<GLsizei>(c.instance_count), c.vertex_offset, c.first_instance);
    }

    void operator()(const CmdDrawIndirect& c) {
        if (!prepare_draw()) return;
        if (!c.buffer || !c.buffer->mem) return;
        const uintptr_t off = static_cast<uintptr_t>(c.buffer->offset + c.offset);
        const GLsizei stride = static_cast<GLsizei>(c.stride);
        if (!c.indexed) {
            glBindBuffer(GL_DRAW_INDIRECT_BUFFER, c.buffer->gl());
            glMultiDrawArraysIndirect(gfx_->fs.topology, reinterpret_cast<const void*>(off),
                                      static_cast<GLsizei>(c.draw_count), stride);
            glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
            return;
        }
        if (!ib_ || !ib_->mem) return;
        const bool u16 = ib_type_ == VK_INDEX_TYPE_UINT16;
        const GLenum type = u16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;
        const VkDeviceSize ib_base = ib_->offset + ib_off_;
        if (ib_base == 0) {
            glBindBuffer(GL_DRAW_INDIRECT_BUFFER, c.buffer->gl());
            glMultiDrawElementsIndirect(gfx_->fs.topology, type, reinterpret_cast<const void*>(off),
                                        static_cast<GLsizei>(c.draw_count), stride);
            glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
            return;
        }
        // GL не умеет смещать index buffer в indirect-команде. Если буфер команд
        // доступен CPU, раскладываем команды на отдельные вызовы.
        if (!c.buffer->mem->map_base) {
            vogl_log_warn("DrawIndexedIndirect: index buffer со смещением и GPU-only буфер команд не поддерживаются");
            return;
        }
        const uint8_t* base = c.buffer->mem->map_base + c.buffer->offset + c.offset;
        const size_t step = c.stride ? c.stride : 20;
        for (uint32_t i = 0; i < c.draw_count; ++i) {
            struct Cmd { uint32_t count, instances, first, base_vertex, base_instance; } d;
            std::memcpy(&d, base + i * step, sizeof(d));
            set_base_instance(d.base_instance);
            const uintptr_t io = static_cast<uintptr_t>(ib_base) + static_cast<uintptr_t>(d.first) * (u16 ? 2 : 4);
            glDrawElementsInstancedBaseVertexBaseInstance(gfx_->fs.topology, static_cast<GLsizei>(d.count), type,
                reinterpret_cast<const void*>(io), static_cast<GLsizei>(d.instances),
                static_cast<GLint>(d.base_vertex), d.base_instance);
        }
    }

    void operator()(const CmdDispatch& c) {
        if (!prepare_dispatch()) return;
        glDispatchCompute(c.x, c.y, c.z);
    }

    void operator()(const CmdDispatchIndirect& c) {
        if (!prepare_dispatch() || !c.buffer || !c.buffer->mem) return;
        glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, c.buffer->gl());
        glDispatchComputeIndirect(static_cast<GLintptr>(c.buffer->offset + c.offset));
        glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, 0);
    }

    // ── Динамическое состояние ──────────────────────────────────────────
    void operator()(const CmdSetViewport& c) {
        if (dyn_viewports_.size() < c.first + c.v.size()) dyn_viewports_.resize(c.first + c.v.size());
        for (size_t i = 0; i < c.v.size(); ++i) dyn_viewports_[c.first + i] = c.v[i];
        vp_dirty_ = true;
    }
    void operator()(const CmdSetScissor& c) {
        if (dyn_scissors_.size() < c.first + c.v.size()) dyn_scissors_.resize(c.first + c.v.size());
        for (size_t i = 0; i < c.v.size(); ++i) dyn_scissors_[c.first + i] = c.v[i];
        sc_dirty_ = true;
    }
    void operator()(const CmdSetLineWidth& c) { dyn_line_width_ = c.width; }
    void operator()(const CmdSetDepthBias& c) { dyn_bias_[0] = c.constant; dyn_bias_[1] = c.clamp; dyn_bias_[2] = c.slope; }
    void operator()(const CmdSetBlendConstants& c) { std::memcpy(dyn_blend_, c.c, sizeof(dyn_blend_)); }
    void operator()(const CmdSetDepthBounds&) {}
    void operator()(const CmdSetStencilCompareMask& c) {
        if (c.faces & VK_STENCIL_FACE_FRONT_BIT) dyn_cmask_[0] = c.value;
        if (c.faces & VK_STENCIL_FACE_BACK_BIT)  dyn_cmask_[1] = c.value;
    }
    void operator()(const CmdSetStencilWriteMask& c) {
        if (c.faces & VK_STENCIL_FACE_FRONT_BIT) dyn_wmask_[0] = c.value;
        if (c.faces & VK_STENCIL_FACE_BACK_BIT)  dyn_wmask_[1] = c.value;
    }
    void operator()(const CmdSetStencilReference& c) {
        if (c.faces & VK_STENCIL_FACE_FRONT_BIT) dyn_ref_[0] = c.value;
        if (c.faces & VK_STENCIL_FACE_BACK_BIT)  dyn_ref_[1] = c.value;
    }

    void operator()(const CmdPushConstants& c) {
        if (c.offset + c.data.size() > sizeof(pc_)) {
            vogl_log_warn("PushConstants: %zu+%u байт > %zu", c.data.size(), c.offset, sizeof(pc_));
            return;
        }
        std::memcpy(pc_ + c.offset, c.data.data(), c.data.size());
        pc_dirty_ = true;
    }

    // ── Копирование буферов ─────────────────────────────────────────────
    void operator()(const CmdCopyBuffer& c) {
        if (!c.src->mem || !c.dst->mem) { vogl_log_warn("CopyBuffer: буфер без памяти"); return; }
        for (const auto& r : c.regions)
            glCopyNamedBufferSubData(c.src->gl(), c.dst->gl(),
                                     static_cast<GLintptr>(c.src->offset + r.srcOffset),
                                     static_cast<GLintptr>(c.dst->offset + r.dstOffset),
                                     static_cast<GLsizeiptr>(r.size));
    }

    void operator()(const CmdUpdateBuffer& c) {
        if (!c.buffer->mem) return;
        glNamedBufferSubData(c.buffer->gl(), static_cast<GLintptr>(c.buffer->offset + c.offset),
                             static_cast<GLsizeiptr>(c.data.size()), c.data.data());
    }

    void operator()(const CmdFillBuffer& c) {
        if (!c.buffer->mem) return;
        VkDeviceSize size = c.size == VK_WHOLE_SIZE ? c.buffer->size - c.offset : c.size;
        size &= ~static_cast<VkDeviceSize>(3);
        if (!size) return;
        const GLuint value = c.data;
        glClearNamedBufferSubData(c.buffer->gl(), GL_R32UI,
                                  static_cast<GLintptr>(c.buffer->offset + c.offset),
                                  static_cast<GLsizeiptr>(size), GL_RED_INTEGER, GL_UNSIGNED_INT, &value);
    }

    // ── Копирование изображений ─────────────────────────────────────────
    void operator()(const CmdCopyBufferToImage& c) { copy_buffer_image(true, c.buffer, c.image, c.regions); }
    void operator()(const CmdCopyImageToBuffer& c) { copy_buffer_image(false, c.buffer, c.image, c.regions); }

    void operator()(const CmdCopyImage& c) {
        if (!c.src->tex || !c.dst->tex) return;
        for (const auto& r : c.regions) {
            const Box s = box_for(c.src, r.srcOffset, r.extent, r.srcSubresource.baseArrayLayer, r.srcSubresource.layerCount);
            const Box d = box_for(c.dst, r.dstOffset, r.extent, r.dstSubresource.baseArrayLayer, r.dstSubresource.layerCount);
            glCopyImageSubData(c.src->tex, c.src->target, static_cast<GLint>(r.srcSubresource.mipLevel), s.x, s.y, s.z,
                               c.dst->tex, c.dst->target, static_cast<GLint>(r.dstSubresource.mipLevel), d.x, d.y, d.z,
                               s.w, s.h, s.d);
        }
        vogl_gl_check("CopyImage");
    }

    void operator()(const CmdBlitImage& c) {
        if (!c.src->tex || !c.dst->tex) return;
        begin_clear_state(false);
        for (const auto& r : c.regions) blit_region(c.src, c.dst, r.srcSubresource, r.srcOffsets,
                                                    r.dstSubresource, r.dstOffsets, c.filter);
        end_clear_state();
    }

    void operator()(const CmdResolveImage& c) {
        if (!c.src->tex || !c.dst->tex) return;
        begin_clear_state(false);
        for (const auto& r : c.regions) {
            VkOffset3D so[2] = {r.srcOffset, {r.srcOffset.x + static_cast<int32_t>(r.extent.width),
                                              r.srcOffset.y + static_cast<int32_t>(r.extent.height),
                                              r.srcOffset.z + static_cast<int32_t>(r.extent.depth)}};
            VkOffset3D dof[2] = {r.dstOffset, {r.dstOffset.x + static_cast<int32_t>(r.extent.width),
                                               r.dstOffset.y + static_cast<int32_t>(r.extent.height),
                                               r.dstOffset.z + static_cast<int32_t>(r.extent.depth)}};
            blit_region(c.src, c.dst, r.srcSubresource, so, r.dstSubresource, dof, VK_FILTER_NEAREST);
        }
        end_clear_state();
    }

    // ── Очистка ─────────────────────────────────────────────────────────
    void operator()(const CmdClearColorImage& c) {
        if (!c.image->tex) return;
        begin_clear_state(false);
        for (const auto& r : c.ranges) {
            const uint32_t levels = r.levelCount == VK_REMAINING_MIP_LEVELS ? c.image->mip_levels - r.baseMipLevel : r.levelCount;
            const uint32_t layers = r.layerCount == VK_REMAINING_ARRAY_LAYERS ? c.image->array_layers - r.baseArrayLayer : r.layerCount;
            for (uint32_t l = 0; l < levels; ++l) {
                const uint32_t level = r.baseMipLevel + l;
                const uint32_t n = c.image->type == VK_IMAGE_TYPE_3D ? vogl_mip_dim(c.image->extent.depth, level) : layers;
                for (uint32_t z = 0; z < n; ++z) {
                    attach_sub(dev_->scratch_fbo_a, GL_COLOR_ATTACHMENT0, c.image, level,
                               c.image->type == VK_IMAGE_TYPE_3D ? z : r.baseArrayLayer + z);
                    glNamedFramebufferDrawBuffer(dev_->scratch_fbo_a, GL_COLOR_ATTACHMENT0);
                    switch (clear_class(c.image->fi)) {
                    case ClearClass::Float: glClearNamedFramebufferfv(dev_->scratch_fbo_a, GL_COLOR, 0, c.color.float32); break;
                    case ClearClass::Sint:  glClearNamedFramebufferiv(dev_->scratch_fbo_a, GL_COLOR, 0, c.color.int32); break;
                    case ClearClass::Uint:  glClearNamedFramebufferuiv(dev_->scratch_fbo_a, GL_COLOR, 0, c.color.uint32); break;
                    }
                }
            }
        }
        glNamedFramebufferTexture(dev_->scratch_fbo_a, GL_COLOR_ATTACHMENT0, 0, 0);
        end_clear_state();
    }

    void operator()(const CmdClearDepthStencilImage& c) {
        if (!c.image->tex) return;
        const uint32_t f = c.image->fi->flags;
        const bool d = (f & FMT_DEPTH) != 0, s = (f & FMT_STENCIL) != 0;
        const GLenum att = (d && s) ? GL_DEPTH_STENCIL_ATTACHMENT : (d ? GL_DEPTH_ATTACHMENT : GL_STENCIL_ATTACHMENT);
        begin_clear_state(false);
        for (const auto& r : c.ranges) {
            const uint32_t levels = r.levelCount == VK_REMAINING_MIP_LEVELS ? c.image->mip_levels - r.baseMipLevel : r.levelCount;
            const uint32_t layers = r.layerCount == VK_REMAINING_ARRAY_LAYERS ? c.image->array_layers - r.baseArrayLayer : r.layerCount;
            const bool cd = d && (r.aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT);
            const bool cs = s && (r.aspectMask & VK_IMAGE_ASPECT_STENCIL_BIT);
            for (uint32_t l = 0; l < levels; ++l) {
                for (uint32_t z = 0; z < layers; ++z) {
                    attach_sub(dev_->scratch_fbo_a, att, c.image, r.baseMipLevel + l, r.baseArrayLayer + z);
                    const GLfloat depth = c.value.depth;
                    const GLint stencil = static_cast<GLint>(c.value.stencil);
                    if (cd && cs) glClearNamedFramebufferfi(dev_->scratch_fbo_a, GL_DEPTH_STENCIL, 0, depth, stencil);
                    else if (cd)  glClearNamedFramebufferfv(dev_->scratch_fbo_a, GL_DEPTH, 0, &depth);
                    else if (cs)  glClearNamedFramebufferiv(dev_->scratch_fbo_a, GL_STENCIL, 0, &stencil);
                }
            }
        }
        glNamedFramebufferTexture(dev_->scratch_fbo_a, att, 0, 0);
        end_clear_state();
    }

    void operator()(const CmdClearAttachments& c) {
        if (!rp_ || !fb_) return;
        const VoglSubpass& sp = rp_->subpasses[subpass_];
        begin_clear_state(true);
        for (const auto& r : c.rects) {
            glScissor(r.rect.offset.x, r.rect.offset.y,
                      static_cast<GLsizei>(r.rect.extent.width), static_cast<GLsizei>(r.rect.extent.height));
            for (const auto& a : c.attachments) {
                if (a.aspectMask & VK_IMAGE_ASPECT_COLOR_BIT) {
                    if (a.colorAttachment >= sp.colors.size() || sp.colors[a.colorAttachment] == VK_ATTACHMENT_UNUSED) continue;
                    const VoglFormatInfo* fi = fb_->views[sp.colors[a.colorAttachment]]->fi;
                    switch (clear_class(fi)) {
                    case ClearClass::Float: glClearNamedFramebufferfv(fb_->fbo, GL_COLOR, a.colorAttachment, a.clearValue.color.float32); break;
                    case ClearClass::Sint:  glClearNamedFramebufferiv(fb_->fbo, GL_COLOR, a.colorAttachment, a.clearValue.color.int32); break;
                    case ClearClass::Uint:  glClearNamedFramebufferuiv(fb_->fbo, GL_COLOR, a.colorAttachment, a.clearValue.color.uint32); break;
                    }
                } else {
                    const bool cd = a.aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT;
                    const bool cs = a.aspectMask & VK_IMAGE_ASPECT_STENCIL_BIT;
                    const GLfloat depth = a.clearValue.depthStencil.depth;
                    const GLint stencil = static_cast<GLint>(a.clearValue.depthStencil.stencil);
                    if (cd && cs) glClearNamedFramebufferfi(fb_->fbo, GL_DEPTH_STENCIL, 0, depth, stencil);
                    else if (cd)  glClearNamedFramebufferfv(fb_->fbo, GL_DEPTH, 0, &depth);
                    else if (cs)  glClearNamedFramebufferiv(fb_->fbo, GL_STENCIL, 0, &stencil);
                }
            }
        }
        end_clear_state();
        sc_dirty_ = true;
    }

    // ── Синхронизация ───────────────────────────────────────────────────
    void operator()(const CmdPipelineBarrier& c) { barrier(c.src_access, c.dst_access); }
    void operator()(const CmdWaitEvents& c) { barrier(c.src_access, c.dst_access); }
    void operator()(const CmdSetEvent& c) { c.event->set.store(true); }
    void operator()(const CmdResetEvent& c) { c.event->set.store(false); }

    void operator()(const CmdExecuteCommands& c) {
        for (const VoglCommandBuffer* sec : c.buffers) run(sec);
    }

    // ── Queries ─────────────────────────────────────────────────────────
    void operator()(const CmdBeginQuery& c) {
        VoglQueryPool* p = c.pool;
        if (c.index >= p->count) return;
        if (!p->ids[c.index]) glGenQueries(1, &p->ids[c.index]);
        const GLenum target = (c.flags & VK_QUERY_CONTROL_PRECISE_BIT) ? GL_SAMPLES_PASSED : GL_ANY_SAMPLES_PASSED;
        p->targets[c.index] = target;
        glBeginQuery(target, p->ids[c.index]);
    }
    void operator()(const CmdEndQuery& c) {
        VoglQueryPool* p = c.pool;
        if (c.index >= p->count) return;
        glEndQuery(p->targets[c.index]);
        p->issued[c.index] = 1;
    }
    void operator()(const CmdResetQueryPool& c) {
        for (uint32_t i = c.first; i < c.first + c.count && i < c.pool->count; ++i) c.pool->issued[i] = 0;
    }
    void operator()(const CmdWriteTimestamp& c) {
        VoglQueryPool* p = c.pool;
        if (c.index >= p->count) return;
        if (!p->ids[c.index]) glGenQueries(1, &p->ids[c.index]);
        p->targets[c.index] = GL_TIMESTAMP;
        glQueryCounter(p->ids[c.index], GL_TIMESTAMP);
        p->issued[c.index] = 1;
    }
    void operator()(const CmdCopyQueryPoolResults& c) {
        if (!c.buffer->mem) return;
        const bool is64 = (c.flags & VK_QUERY_RESULT_64_BIT) != 0;
        const bool avail = (c.flags & VK_QUERY_RESULT_WITH_AVAILABILITY_BIT) != 0;
        const bool wait = (c.flags & VK_QUERY_RESULT_WAIT_BIT) != 0;
        for (uint32_t i = 0; i < c.count; ++i) {
            uint64_t v = 0;
            const bool ready = vogl_query_result(c.pool, c.first + i, wait, &v);
            uint8_t tmp[16] = {};
            size_t n = 0;
            auto put = [&](uint64_t x) {
                if (is64) { std::memcpy(tmp + n, &x, 8); n += 8; }
                else { const uint32_t x32 = static_cast<uint32_t>(x); std::memcpy(tmp + n, &x32, 4); n += 4; }
            };
            if (ready || (c.flags & VK_QUERY_RESULT_PARTIAL_BIT)) put(v);
            else if (avail) put(0); // слот результата пропущен — ниже запишем только доступность
            if (avail) put(ready ? 1 : 0);
            if (!n) continue;
            const VkDeviceSize dst = c.buffer->offset + c.offset + static_cast<VkDeviceSize>(i) * c.stride;
            glNamedBufferSubData(c.buffer->gl(), static_cast<GLintptr>(dst), static_cast<GLsizeiptr>(n), tmp);
        }
    }

private:
    struct SetBind { VoglDescriptorSet* set = nullptr; std::vector<uint32_t> dyn; };
    struct VB { VoglBuffer* buf = nullptr; VkDeviceSize off = 0; };

    VoglDevice* dev_;
    const VoglGLCaps& caps_;

    // Кэш фиксированного состояния GL.
    VoglFixedState cur_;
    bool cur_valid_ = false;
    bool vp_dirty_ = true, sc_dirty_ = true;

    // Динамическое состояние.
    std::vector<VkViewport> dyn_viewports_;
    std::vector<VkRect2D> dyn_scissors_;
    float dyn_line_width_ = 1.0f;
    float dyn_bias_[3] = {0, 0, 0};
    float dyn_blend_[4] = {0, 0, 0, 0};
    uint32_t dyn_cmask_[2] = {0xFF, 0xFF}, dyn_wmask_[2] = {0xFF, 0xFF}, dyn_ref_[2] = {0, 0};

    // Привязки.
    VoglPipeline* gfx_ = nullptr;
    VoglPipeline* comp_ = nullptr;
    SetBind gsets_[8], csets_[8];
    bool gsets_dirty_ = true, csets_dirty_ = true;
    VB vb_[32];
    uint32_t vb_dirty_ = ~0u;
    VoglBuffer* ib_ = nullptr;
    VkDeviceSize ib_off_ = 0;
    VkIndexType ib_type_ = VK_INDEX_TYPE_UINT16;
    bool ib_dirty_ = true;
    uint8_t pc_[256];
    bool pc_dirty_ = true;
    GLuint program_ = 0;
    GLuint vao_ = 0;

    // Render pass.
    VoglRenderPass* rp_ = nullptr;
    VoglFramebuffer* fb_ = nullptr;
    uint32_t subpass_ = 0;
    VkRect2D area_{};

    // ── Framebuffer ─────────────────────────────────────────────────────
    void ensure_fbo(VoglFramebuffer* fb) {
        if (fb->fbo) return;
        glCreateFramebuffers(1, &fb->fbo);
        for (size_t i = 0; i < fb->views.size(); ++i) {
            const VoglImageView* v = fb->views[i];
            glNamedFramebufferTexture(fb->fbo, fb->gl_attachment[i], v->tex, static_cast<GLint>(v->attach_level));
        }
        glNamedFramebufferReadBuffer(fb->fbo, GL_NONE);
        const GLenum st = glCheckNamedFramebufferStatus(fb->fbo, GL_DRAW_FRAMEBUFFER);
        if (st != GL_FRAMEBUFFER_COMPLETE)
            vogl_log_warn("Framebuffer неполон: статус 0x%x (%u вложений, %ux%u)",
                          st, static_cast<unsigned>(fb->views.size()), fb->width, fb->height);
    }

    void apply_subpass() {
        const VoglSubpass& sp = rp_->subpasses[subpass_];
        GLenum bufs[8];
        int n = 0;
        for (size_t j = 0; j < sp.colors.size() && n < 8; ++j) {
            const uint32_t a = sp.colors[j];
            bufs[n++] = (a == VK_ATTACHMENT_UNUSED || a >= fb_->views.size()) ? GL_NONE : fb_->gl_attachment[a];
        }
        if (n > 0) glNamedFramebufferDrawBuffers(fb_->fbo, n, bufs);
        else glNamedFramebufferDrawBuffer(fb_->fbo, GL_NONE);
    }

    void resolve_subpass() {
        const VoglSubpass& sp = rp_->subpasses[subpass_];
        if (sp.resolves.empty()) return;
        begin_clear_state(false);
        for (size_t j = 0; j < sp.resolves.size() && j < sp.colors.size(); ++j) {
            const uint32_t r = sp.resolves[j], s = sp.colors[j];
            if (r == VK_ATTACHMENT_UNUSED || s == VK_ATTACHMENT_UNUSED) continue;
            const VoglImageView* sv = fb_->views[s];
            const VoglImageView* dv = fb_->views[r];
            glNamedFramebufferTexture(dev_->scratch_fbo_a, GL_COLOR_ATTACHMENT0, sv->tex, 0);
            glNamedFramebufferTexture(dev_->scratch_fbo_b, GL_COLOR_ATTACHMENT0, dv->tex, 0);
            glNamedFramebufferReadBuffer(dev_->scratch_fbo_a, GL_COLOR_ATTACHMENT0);
            glNamedFramebufferDrawBuffer(dev_->scratch_fbo_b, GL_COLOR_ATTACHMENT0);
            const GLint w = static_cast<GLint>(fb_->width), h = static_cast<GLint>(fb_->height);
            glBlitNamedFramebuffer(dev_->scratch_fbo_a, dev_->scratch_fbo_b, 0, 0, w, h, 0, 0, w, h,
                                   GL_COLOR_BUFFER_BIT, GL_NEAREST);
        }
        glNamedFramebufferTexture(dev_->scratch_fbo_a, GL_COLOR_ATTACHMENT0, 0, 0);
        glNamedFramebufferTexture(dev_->scratch_fbo_b, GL_COLOR_ATTACHMENT0, 0, 0);
        end_clear_state();
    }

    // Подготовка GL к clear/blit: маски записи сняты, scissor выключен (или
    // ограничен областью render pass).
    void begin_clear_state(bool use_render_area) {
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDepthMask(GL_TRUE);
        glStencilMask(~0u);
        glDisable(GL_RASTERIZER_DISCARD);
        if (use_render_area) {
            glEnable(GL_SCISSOR_TEST);
            glScissor(area_.offset.x, area_.offset.y,
                      static_cast<GLsizei>(area_.extent.width), static_cast<GLsizei>(area_.extent.height));
        } else {
            glDisable(GL_SCISSOR_TEST);
        }
        // Для glColorMaski: сбрасываем индексированные маски.
        for (GLuint i = 0; i < static_cast<GLuint>(std::min(caps_.max_draw_buffers, 8)); ++i)
            glColorMaski(i, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }

    void end_clear_state() {
        glEnable(GL_SCISSOR_TEST);
        cur_valid_ = false;     // маски/scissor изменены — состояние надо применить заново
        sc_dirty_ = vp_dirty_ = true;
    }

    void attach_sub(GLuint fbo, GLenum att, const VoglImage* im, uint32_t level, uint32_t layer) {
        if (is_layered_target(im->target))
            glNamedFramebufferTextureLayer(fbo, att, im->tex, static_cast<GLint>(level), static_cast<GLint>(layer));
        else
            glNamedFramebufferTexture(fbo, att, im->tex, static_cast<GLint>(level));
    }

    void blit_region(const VoglImage* src, const VoglImage* dst,
                     const VkImageSubresourceLayers& ss, const VkOffset3D so[2],
                     const VkImageSubresourceLayers& ds, const VkOffset3D dof[2], VkFilter filter)
    {
        GLbitfield mask = 0;
        GLenum att = GL_COLOR_ATTACHMENT0;
        const uint32_t f = src->fi->flags;
        if (ss.aspectMask & VK_IMAGE_ASPECT_COLOR_BIT) {
            mask = GL_COLOR_BUFFER_BIT;
        } else {
            if (ss.aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT)   mask |= GL_DEPTH_BUFFER_BIT;
            if (ss.aspectMask & VK_IMAGE_ASPECT_STENCIL_BIT) mask |= GL_STENCIL_BUFFER_BIT;
            att = ((f & FMT_DEPTH) && (f & FMT_STENCIL)) ? GL_DEPTH_STENCIL_ATTACHMENT
                : ((f & FMT_DEPTH) ? GL_DEPTH_ATTACHMENT : GL_STENCIL_ATTACHMENT);
        }
        const bool linear_ok = (mask == GL_COLOR_BUFFER_BIT) && !(f & FMT_INT);
        const GLenum gl_filter = (filter == VK_FILTER_LINEAR && linear_ok) ? GL_LINEAR : GL_NEAREST;

        const uint32_t n = (src->type == VK_IMAGE_TYPE_3D)
            ? static_cast<uint32_t>(std::abs(so[1].z - so[0].z)) : ss.layerCount;
        for (uint32_t i = 0; i < std::max(n, 1u); ++i) {
            const uint32_t sl = src->type == VK_IMAGE_TYPE_3D ? static_cast<uint32_t>(so[0].z) + i : ss.baseArrayLayer + i;
            const uint32_t dl = dst->type == VK_IMAGE_TYPE_3D ? static_cast<uint32_t>(dof[0].z) + i : ds.baseArrayLayer + i;
            attach_sub(dev_->scratch_fbo_a, att, src, ss.mipLevel, sl);
            attach_sub(dev_->scratch_fbo_b, att, dst, ds.mipLevel, dl);
            if (mask == GL_COLOR_BUFFER_BIT) {
                glNamedFramebufferReadBuffer(dev_->scratch_fbo_a, GL_COLOR_ATTACHMENT0);
                glNamedFramebufferDrawBuffer(dev_->scratch_fbo_b, GL_COLOR_ATTACHMENT0);
            } else {
                glNamedFramebufferReadBuffer(dev_->scratch_fbo_a, GL_NONE);
                glNamedFramebufferDrawBuffer(dev_->scratch_fbo_b, GL_NONE);
            }
            glBlitNamedFramebuffer(dev_->scratch_fbo_a, dev_->scratch_fbo_b,
                                   so[0].x, so[0].y, so[1].x, so[1].y,
                                   dof[0].x, dof[0].y, dof[1].x, dof[1].y, mask, gl_filter);
        }
        glNamedFramebufferTexture(dev_->scratch_fbo_a, att, 0, 0);
        glNamedFramebufferTexture(dev_->scratch_fbo_b, att, 0, 0);
        vogl_gl_check("BlitImage");
    }

    // ── Buffer <-> Image ────────────────────────────────────────────────
    void copy_buffer_image(bool to_image, VoglBuffer* buf, VoglImage* im,
                           const std::vector<VkBufferImageCopy>& regions)
    {
        if (!buf->mem || !im->tex) { vogl_log_warn("CopyBuffer<->Image: объект без памяти"); return; }
        const VoglFormatInfo* fi = im->fi;
        const bool comp = (fi->flags & FMT_COMPRESSED) != 0;
        const GLenum pbo = to_image ? GL_PIXEL_UNPACK_BUFFER : GL_PIXEL_PACK_BUFFER;
        glBindBuffer(pbo, buf->gl());

        for (const auto& r : regions) {
            const GLint row_len = static_cast<GLint>(r.bufferRowLength ? r.bufferRowLength : r.imageExtent.width);
            const GLint img_h = static_cast<GLint>(r.bufferImageHeight ? r.bufferImageHeight : r.imageExtent.height);
            glPixelStorei(to_image ? GL_UNPACK_ROW_LENGTH : GL_PACK_ROW_LENGTH, row_len);
            glPixelStorei(to_image ? GL_UNPACK_IMAGE_HEIGHT : GL_PACK_IMAGE_HEIGHT, img_h);
            if (comp) {
                const GLenum bw = to_image ? GL_UNPACK_COMPRESSED_BLOCK_WIDTH : GL_PACK_COMPRESSED_BLOCK_WIDTH;
                glPixelStorei(bw, fi->block_w);
                glPixelStorei(to_image ? GL_UNPACK_COMPRESSED_BLOCK_HEIGHT : GL_PACK_COMPRESSED_BLOCK_HEIGHT, fi->block_h);
                glPixelStorei(to_image ? GL_UNPACK_COMPRESSED_BLOCK_DEPTH : GL_PACK_COMPRESSED_BLOCK_DEPTH, 1);
                glPixelStorei(to_image ? GL_UNPACK_COMPRESSED_BLOCK_SIZE : GL_PACK_COMPRESSED_BLOCK_SIZE, fi->block_bytes);
            }
            const Box b = box_for(im, r.imageOffset, r.imageExtent, r.imageSubresource.baseArrayLayer,
                                  r.imageSubresource.layerCount);
            const GLint level = static_cast<GLint>(r.imageSubresource.mipLevel);
            const uintptr_t off = static_cast<uintptr_t>(buf->offset + r.bufferOffset);
            const void* ptr = reinterpret_cast<const void*>(off);
            GLenum format, type;
            transfer_format(fi, r.imageSubresource.aspectMask, &format, &type);

            if (to_image) {
                if (comp) {
                    const GLsizei blocks_x = static_cast<GLsizei>(vogl_ceil_div(b.w, fi->block_w));
                    const GLsizei blocks_y = static_cast<GLsizei>(vogl_ceil_div(b.h, fi->block_h));
                    const GLsizei size = blocks_x * blocks_y * std::max(b.d, 1) * fi->block_bytes;
                    switch (im->target) {
                    case GL_TEXTURE_2D: case GL_TEXTURE_1D_ARRAY:
                        glCompressedTextureSubImage2D(im->tex, level, b.x, b.y, b.w, b.h, fi->internal, size, ptr); break;
                    default:
                        glCompressedTextureSubImage3D(im->tex, level, b.x, b.y, b.z, b.w, b.h, b.d, fi->internal, size, ptr); break;
                    }
                } else {
                    switch (im->target) {
                    case GL_TEXTURE_1D:
                        glTextureSubImage1D(im->tex, level, b.x, b.w, format, type, ptr); break;
                    case GL_TEXTURE_2D: case GL_TEXTURE_1D_ARRAY:
                        glTextureSubImage2D(im->tex, level, b.x, b.y, b.w, b.h, format, type, ptr); break;
                    default:
                        glTextureSubImage3D(im->tex, level, b.x, b.y, b.z, b.w, b.h, b.d, format, type, ptr); break;
                    }
                }
            } else {
                const GLsizei avail = static_cast<GLsizei>(std::min<VkDeviceSize>(buf->size - r.bufferOffset, 0x7FFFFFFF));
                void* wptr = const_cast<void*>(ptr);
                if (comp) {
                    glGetCompressedTextureSubImage(im->tex, level, b.x, b.y, b.z, b.w, b.h, b.d, avail, wptr);
                } else {
                    glGetTextureSubImage(im->tex, level, b.x, b.y, b.z, b.w, b.h, b.d, format, type, avail, wptr);
                }
            }
            vogl_gl_check(to_image ? "CopyBufferToImage" : "CopyImageToBuffer");
        }

        // Сброс pixel store и PBO.
        glPixelStorei(to_image ? GL_UNPACK_ROW_LENGTH : GL_PACK_ROW_LENGTH, 0);
        glPixelStorei(to_image ? GL_UNPACK_IMAGE_HEIGHT : GL_PACK_IMAGE_HEIGHT, 0);
        if (comp) {
            glPixelStorei(to_image ? GL_UNPACK_COMPRESSED_BLOCK_WIDTH : GL_PACK_COMPRESSED_BLOCK_WIDTH, 0);
            glPixelStorei(to_image ? GL_UNPACK_COMPRESSED_BLOCK_HEIGHT : GL_PACK_COMPRESSED_BLOCK_HEIGHT, 0);
            glPixelStorei(to_image ? GL_UNPACK_COMPRESSED_BLOCK_DEPTH : GL_PACK_COMPRESSED_BLOCK_DEPTH, 0);
            glPixelStorei(to_image ? GL_UNPACK_COMPRESSED_BLOCK_SIZE : GL_PACK_COMPRESSED_BLOCK_SIZE, 0);
        }
        glBindBuffer(pbo, 0);
    }

    // ── Барьеры ─────────────────────────────────────────────────────────
    void barrier(VkAccessFlags src, VkAccessFlags dst) {
        const bool src_writes_shader = (src & (VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_MEMORY_WRITE_BIT)) != 0;
        const bool to_host = (dst & (VK_ACCESS_HOST_READ_BIT | VK_ACCESS_MEMORY_READ_BIT)) != 0;
        if ((src_writes_shader && dst) || to_host) {
            const GLbitfield bits = barrier_bits(dst);
            if (bits) glMemoryBarrier(bits);
        }
        // Обратная связь «вложение → чтение шейдером» внутри render pass.
        if (rp_ && (src & (VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT)) &&
            (dst & (VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_INPUT_ATTACHMENT_READ_BIT)))
            glTextureBarrier();
    }

    // ── Подготовка draw ─────────────────────────────────────────────────
    static GLenum gl_face(int i) { return i == 0 ? GL_FRONT : GL_BACK; }

    void apply_fixed(const VoglFixedState& w) {
        const bool f = !cur_valid_;
        auto en = [](GLenum cap, bool on) { if (on) glEnable(cap); else glDisable(cap); };

        if (f || w.depth_clamp != cur_.depth_clamp) en(GL_DEPTH_CLAMP, w.depth_clamp);
        if (f || w.discard != cur_.discard) en(GL_RASTERIZER_DISCARD, w.discard);
        if (f || w.polygon_mode != cur_.polygon_mode) glPolygonMode(GL_FRONT_AND_BACK, w.polygon_mode);
        if (f || w.cull_mode != cur_.cull_mode) {
            if (w.cull_mode) { glEnable(GL_CULL_FACE); glCullFace(w.cull_mode); }
            else glDisable(GL_CULL_FACE);
        }
        if (f || w.front_face != cur_.front_face) glFrontFace(w.front_face);

        if (f || w.depth_bias != cur_.depth_bias || w.polygon_mode != cur_.polygon_mode ||
            w.bias_const != cur_.bias_const || w.bias_slope != cur_.bias_slope || w.bias_clamp != cur_.bias_clamp) {
            en(GL_POLYGON_OFFSET_FILL, w.depth_bias && w.polygon_mode == GL_FILL);
            en(GL_POLYGON_OFFSET_LINE, w.depth_bias && w.polygon_mode == GL_LINE);
            en(GL_POLYGON_OFFSET_POINT, w.depth_bias && w.polygon_mode == GL_POINT);
            if (w.depth_bias) {
                const auto clamp_proc = caps_.polygon_offset_clamp
                    ? polygon_offset_clamp_proc() : nullptr;
                if (clamp_proc && w.bias_clamp != 0.0f)
                    clamp_proc(w.bias_slope, w.bias_const, w.bias_clamp);
                else
                    glPolygonOffset(w.bias_slope, w.bias_const);
            }
        }
        if (f || w.prim_restart != cur_.prim_restart) en(GL_PRIMITIVE_RESTART_FIXED_INDEX, w.prim_restart);

        // multisample
        if (f || w.sample_shading != cur_.sample_shading || w.min_sample_shading != cur_.min_sample_shading) {
            en(GL_SAMPLE_SHADING, w.sample_shading);
            if (w.sample_shading) glMinSampleShading(w.min_sample_shading);
        }
        if (f || w.alpha_to_coverage != cur_.alpha_to_coverage) en(GL_SAMPLE_ALPHA_TO_COVERAGE, w.alpha_to_coverage);
        if (f || w.alpha_to_one != cur_.alpha_to_one) en(GL_SAMPLE_ALPHA_TO_ONE, w.alpha_to_one);
        if (f || w.has_sample_mask != cur_.has_sample_mask || w.sample_mask != cur_.sample_mask) {
            en(GL_SAMPLE_MASK, w.has_sample_mask);
            if (w.has_sample_mask) glSampleMaski(0, w.sample_mask);
        }

        // depth
        if (f || w.depth_test != cur_.depth_test) en(GL_DEPTH_TEST, w.depth_test);
        if (f || w.depth_func != cur_.depth_func) glDepthFunc(w.depth_func);
        if (f || w.depth_write != cur_.depth_write) glDepthMask(w.depth_write ? GL_TRUE : GL_FALSE);

        // stencil
        if (f || w.stencil_test != cur_.stencil_test) en(GL_STENCIL_TEST, w.stencil_test);
        for (int i = 0; i < 2; ++i) {
            const VoglStencilFace& a = i == 0 ? w.front : w.back;
            const VoglStencilFace& c = i == 0 ? cur_.front : cur_.back;
            const GLenum face = gl_face(i);
            if (f || a.func != c.func || a.reference != c.reference || a.compare_mask != c.compare_mask)
                glStencilFuncSeparate(face, a.func, static_cast<GLint>(a.reference), a.compare_mask);
            if (f || a.fail != c.fail || a.pass != c.pass || a.depth_fail != c.depth_fail)
                glStencilOpSeparate(face, a.fail, a.depth_fail, a.pass);
            if (f || a.write_mask != c.write_mask) glStencilMaskSeparate(face, a.write_mask);
        }

        // blend (по вложениям)
        const int n = std::min(caps_.max_draw_buffers, 8);
        for (int i = 0; i < n; ++i) {
            const VoglBlendAttachment& a = w.att[i];
            const VoglBlendAttachment& c = cur_.att[i];
            const GLuint gi = static_cast<GLuint>(i);
            if (f || a.enable != c.enable) { if (a.enable) glEnablei(GL_BLEND, gi); else glDisablei(GL_BLEND, gi); }
            if (f || a.src_rgb != c.src_rgb || a.dst_rgb != c.dst_rgb || a.src_a != c.src_a || a.dst_a != c.dst_a)
                glBlendFuncSeparatei(gi, a.src_rgb, a.dst_rgb, a.src_a, a.dst_a);
            if (f || a.op_rgb != c.op_rgb || a.op_a != c.op_a) glBlendEquationSeparatei(gi, a.op_rgb, a.op_a);
            if (f || a.write_mask != c.write_mask)
                glColorMaski(gi, (a.write_mask & 1) != 0, (a.write_mask & 2) != 0,
                             (a.write_mask & 4) != 0, (a.write_mask & 8) != 0);
        }
        if (f || std::memcmp(w.blend_const, cur_.blend_const, sizeof(w.blend_const)) != 0)
            glBlendColor(w.blend_const[0], w.blend_const[1], w.blend_const[2], w.blend_const[3]);
        if (f || w.logic_op_enable != cur_.logic_op_enable) en(GL_COLOR_LOGIC_OP, w.logic_op_enable);
        if (f || w.logic_op != cur_.logic_op) glLogicOp(w.logic_op);
        if (w.topology == GL_PATCHES && (f || w.patch_vertices != cur_.patch_vertices))
            glPatchParameteri(GL_PATCH_VERTICES, static_cast<GLint>(w.patch_vertices));

        cur_ = w;
        cur_valid_ = true;
    }

    VoglFixedState effective_state(const VoglPipeline* p) const {
        VoglFixedState w = p->fs;
        const uint32_t d = p->dynamic_mask;
        if (d & VOGL_DYN_LINE_WIDTH) w.line_width = dyn_line_width_;
        if (d & VOGL_DYN_DEPTH_BIAS) { w.bias_const = dyn_bias_[0]; w.bias_clamp = dyn_bias_[1]; w.bias_slope = dyn_bias_[2]; }
        if (d & VOGL_DYN_BLEND_CONST) std::memcpy(w.blend_const, dyn_blend_, sizeof(w.blend_const));
        if (d & VOGL_DYN_STENCIL_CMASK) { w.front.compare_mask = dyn_cmask_[0]; w.back.compare_mask = dyn_cmask_[1]; }
        if (d & VOGL_DYN_STENCIL_WMASK) { w.front.write_mask = dyn_wmask_[0]; w.back.write_mask = dyn_wmask_[1]; }
        if (d & VOGL_DYN_STENCIL_REF)   { w.front.reference = dyn_ref_[0]; w.back.reference = dyn_ref_[1]; }
        return w;
    }

    void apply_viewport_scissor(const VoglPipeline* p) {
        if (!vp_dirty_ && !sc_dirty_) return;
        const bool dyn_vp = (p->dynamic_mask & VOGL_DYN_VIEWPORT) != 0;
        const bool dyn_sc = (p->dynamic_mask & VOGL_DYN_SCISSOR) != 0;
        std::vector<VkViewport> vps = dyn_vp ? dyn_viewports_ : p->static_viewports;
        std::vector<VkRect2D> scs = dyn_sc ? dyn_scissors_ : p->static_scissors;
        if (vps.empty()) vps.push_back({static_cast<float>(area_.offset.x), static_cast<float>(area_.offset.y),
                                        static_cast<float>(area_.extent.width), static_cast<float>(area_.extent.height), 0, 1});
        if (scs.empty()) scs.push_back(area_);
        const size_t nv = std::min<size_t>(vps.size(), static_cast<size_t>(std::max(caps_.max_viewports, 1)));
        const size_t ns = std::min<size_t>(scs.size(), static_cast<size_t>(std::max(caps_.max_viewports, 1)));

        std::vector<GLfloat> vp(nv * 4);
        std::vector<GLdouble> dr(nv * 2);
        // Отрицательная высота (VK_KHR_maintenance1): область — [y+height, y], а
        // инверсию по Y делает вершинный шейдер (vogl_flip_y), т.к. GL не принимает
        // отрицательный viewport. Знак берётся по viewport 0.
        bool flip_y = false;
        for (size_t i = 0; i < nv; ++i) {
            float y = vps[i].y, h = vps[i].height;
            if (h < 0.0f) { y += h; h = -h; if (i == 0) flip_y = true; }
            vp[i * 4 + 0] = vps[i].x; vp[i * 4 + 1] = y;
            vp[i * 4 + 2] = vps[i].width; vp[i * 4 + 3] = h;
            dr[i * 2 + 0] = vps[i].minDepth; dr[i * 2 + 1] = vps[i].maxDepth;
        }
        glViewportArrayv(0, static_cast<GLsizei>(nv), vp.data());
        glDepthRangeArrayv(0, static_cast<GLsizei>(nv), dr.data());
        if (p->flip_y_loc >= 0) {
            glProgramUniform1f(p->program, p->flip_y_loc, flip_y ? -1.0f : 1.0f);
        } else if (flip_y) {
            vogl_log_warn("Viewport с отрицательной высотой при tessellation/geometry шейдерах не поддерживается — Y не инвертирован");
        }

        std::vector<GLint> sc(ns * 4);
        for (size_t i = 0; i < ns; ++i) {
            sc[i * 4 + 0] = scs[i].offset.x; sc[i * 4 + 1] = scs[i].offset.y;
            sc[i * 4 + 2] = static_cast<GLint>(std::min<uint32_t>(scs[i].extent.width, 0x7FFFFFFF));
            sc[i * 4 + 3] = static_cast<GLint>(std::min<uint32_t>(scs[i].extent.height, 0x7FFFFFFF));
        }
        glScissorArrayv(0, static_cast<GLsizei>(ns), sc.data());
        vp_dirty_ = sc_dirty_ = false;
    }

    // ── Дескрипторы ─────────────────────────────────────────────────────
    static void bind_range(GLenum target, GLuint index, const VoglBuffer* buf, VkDeviceSize off, VkDeviceSize range,
                           GLint max_size)
    {
        if (!buf || !buf->mem) { glBindBufferRange(target, index, 0, 0, 0); return; }
        VkDeviceSize size = range == VK_WHOLE_SIZE ? buf->size - off : range;
        if (size > static_cast<VkDeviceSize>(max_size)) size = static_cast<VkDeviceSize>(max_size);
        glBindBufferRange(target, index, buf->gl(), static_cast<GLintptr>(buf->offset + off),
                          static_cast<GLsizeiptr>(size));
    }

    void apply_descriptors(const VoglPipeline* p, SetBind* sets) {
        const VoglPipelineLayout* L = p->layout;
        for (size_t s = 0; s < L->sets.size() && s < 8; ++s) {
            VoglDescriptorSet* ds = sets[s].set;
            const VoglDescriptorSetLayout* sl = L->sets[s];
            if (!ds || !sl) continue;
            size_t dyn_i = 0;
            for (size_t b = 0; b < sl->bindings.size(); ++b) {
                const VoglBindingInfo& bi = sl->bindings[b];
                const int32_t base = L->gl_base[s][b];
                const bool dynamic = vogl_desc_is_dynamic(bi.type);
                for (uint32_t e = 0; e < bi.count && e < ds->slots[b].size(); ++e) {
                    const VoglDescriptor& d = ds->slots[b][e];
                    VkDeviceSize dyn_off = 0;
                    if (dynamic) { dyn_off = dyn_i < sets[s].dyn.size() ? sets[s].dyn[dyn_i] : 0; ++dyn_i; }
                    if (base < 0) continue;
                    const GLuint idx = static_cast<GLuint>(base) + e;
                    switch (bi.type) {
                    case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
                    case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC:
                        if (p->ubo_as_ssbo) {
                            // Шейдеры pipeline-а переведены UBO→SSBO: буфер идёт в слот-двойник
                            // пространства SSBO (одинаковый для всех стадий).
                            const int32_t alias = L->gl_ubo_alias[s][b];
                            if (alias >= 0)
                                bind_range(GL_SHADER_STORAGE_BUFFER, static_cast<GLuint>(alias) + e, d.buffer,
                                           d.offset + dyn_off, d.range,
                                           static_cast<GLint>(std::min<int64_t>(caps_.max_ssbo_size, 0x7FFFFFFF)));
                        } else {
                            bind_range(GL_UNIFORM_BUFFER, idx, d.buffer, d.offset + dyn_off, d.range, caps_.max_ubo_size);
                        }
                        break;
                    case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:
                    case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC:
                        bind_range(GL_SHADER_STORAGE_BUFFER, idx, d.buffer, d.offset + dyn_off, d.range,
                                   static_cast<GLint>(std::min<int64_t>(caps_.max_ssbo_size, 0x7FFFFFFF)));
                        break;
                    case VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER: {
                        glBindTextureUnit(idx, d.view ? d.view->tex : dev_->dummy_tex_2d);
                        const VoglSampler* smp = d.sampler;
                        if (!smp && e < bi.immutable_samplers.size()) smp = bi.immutable_samplers[e];
                        glBindSampler(idx, smp ? smp->id : dev_->dummy_sampler);
                        break;
                    }
                    case VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER:
                        glBindTextureUnit(idx, d.bview ? d.bview->tex : 0);
                        glBindSampler(idx, 0);
                        break;
                    case VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:
                        if (d.view) {
                            const bool layered = d.view->layer_count > 1 || d.view->target == GL_TEXTURE_3D;
                            glBindImageTexture(idx, d.view->tex, 0, layered ? GL_TRUE : GL_FALSE, 0,
                                               GL_READ_WRITE, d.view->internal);
                        } else {
                            glBindImageTexture(idx, 0, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA8);
                        }
                        break;
                    case VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER:
                        if (d.bview) glBindImageTexture(idx, d.bview->tex, 0, GL_FALSE, 0, GL_READ_WRITE, d.bview->internal);
                        break;
                    default: break;
                    }
                }
            }
        }

        // Пары separate image + sampler.
        for (const VoglTexPair& tp : p->pairs) {
            const bool dummy_smp = tp.smp_set == UINT32_MAX;
            if (tp.img_set >= 8 || (!dummy_smp && tp.smp_set >= 8)) continue;
            VoglDescriptorSet* is = sets[tp.img_set].set;
            if (dummy_smp) {
                if (!is) continue;
                const int ib0 = is->layout->index_of(tp.img_binding);
                if (ib0 < 0) continue;
                const auto& iv0 = is->slots[static_cast<size_t>(ib0)];
                for (uint32_t e = 0; e < tp.count && e < iv0.size(); ++e) {
                    glBindTextureUnit(tp.unit + e, iv0[e].view ? iv0[e].view->tex : dev_->dummy_tex_2d);
                    glBindSampler(tp.unit + e, dev_->dummy_sampler);
                }
                continue;
            }
            VoglDescriptorSet* ss = sets[tp.smp_set].set;
            if (!is || !ss) continue;
            const int ib = is->layout->index_of(tp.img_binding);
            const int sb = ss->layout->index_of(tp.smp_binding);
            if (ib < 0 || sb < 0) continue;
            const auto& iv = is->slots[static_cast<size_t>(ib)];
            const auto& sv = ss->slots[static_cast<size_t>(sb)];
            const VoglBindingInfo& sbi = ss->layout->bindings[static_cast<size_t>(sb)];
            for (uint32_t e = 0; e < tp.count && e < iv.size(); ++e) {
                const uint32_t se = std::min<uint32_t>(sv.empty() ? 0 : (tp.smp_count > 1 ? e : 0),
                                                       sv.empty() ? 0 : static_cast<uint32_t>(sv.size() - 1));
                const VoglSampler* smp = sv.empty() ? nullptr : sv[se].sampler;
                if (!smp && se < sbi.immutable_samplers.size()) smp = sbi.immutable_samplers[se];
                glBindTextureUnit(tp.unit + e, iv[e].view ? iv[e].view->tex : dev_->dummy_tex_2d);
                glBindSampler(tp.unit + e, smp ? smp->id : dev_->dummy_sampler);
            }
        }
    }

    void apply_push_constants(const VoglPipeline* p) {
        if (!p->uses_push_constants || !pc_dirty_) return;
        size_t size = vogl_align_up(std::max<uint32_t>(p->layout->push_size, 16), 16);
        size = std::min<size_t>(size, sizeof(pc_));
        VkDeviceSize pos = vogl_align_up(dev_->push_ring_pos, static_cast<uint64_t>(caps_.ubo_align));
        if (pos + size > dev_->push_ring_size) pos = 0;
        glNamedBufferSubData(dev_->push_ring, static_cast<GLintptr>(pos), static_cast<GLsizeiptr>(size), pc_);
        glBindBufferRange(GL_UNIFORM_BUFFER, p->layout->pc_ubo_binding, dev_->push_ring,
                          static_cast<GLintptr>(pos), static_cast<GLsizeiptr>(size));
        dev_->push_ring_pos = pos + size;
        pc_dirty_ = false;
    }

    void set_base_instance(uint32_t first_instance) {
        if (gfx_ && gfx_->base_instance_loc >= 0)
            glProgramUniform1i(gfx_->program, gfx_->base_instance_loc, static_cast<GLint>(first_instance));
    }

    bool prepare_draw() {
        if (!gfx_ || !rp_ || !fb_) {
            vogl_log_warn("Draw без pipeline или render pass — пропущен");
            return false;
        }
        if (program_ != gfx_->program) { glUseProgram(gfx_->program); program_ = gfx_->program; }
        if (vao_ != gfx_->vao) { glBindVertexArray(gfx_->vao); vao_ = gfx_->vao; vb_dirty_ = ~0u; ib_dirty_ = true; }

        apply_fixed(effective_state(gfx_));
        apply_viewport_scissor(gfx_);

        if (gsets_dirty_) { apply_descriptors(gfx_, gsets_); gsets_dirty_ = false; }
        apply_push_constants(gfx_);

        for (const auto& b : gfx_->vertex_bindings) {
            if (b.binding >= 32 || !(vb_dirty_ & (1u << b.binding))) continue;
            const VB& v = vb_[b.binding];
            if (v.buf && v.buf->mem)
                glVertexArrayVertexBuffer(gfx_->vao, b.binding, v.buf->gl(),
                                          static_cast<GLintptr>(v.buf->offset + v.off), static_cast<GLsizei>(b.stride));
            else
                glVertexArrayVertexBuffer(gfx_->vao, b.binding, 0, 0, static_cast<GLsizei>(b.stride));
            vb_dirty_ &= ~(1u << b.binding);
        }
        if (ib_dirty_) {
            glVertexArrayElementBuffer(gfx_->vao, (ib_ && ib_->mem) ? ib_->gl() : 0);
            ib_dirty_ = false;
        }
        return true;
    }

    bool prepare_dispatch() {
        if (!comp_) { vogl_log_warn("Dispatch без compute pipeline — пропущен"); return false; }
        if (program_ != comp_->program) { glUseProgram(comp_->program); program_ = comp_->program; }
        if (csets_dirty_) { apply_descriptors(comp_, csets_); csets_dirty_ = false; }
        apply_push_constants(comp_);
        return true;
    }
};

} // namespace

// ═════════════════════════════════════════════════════════════════════════════

void vogl_execute_command_buffer(VoglDevice* dev, const VoglCommandBuffer* cb) {
    Executor ex(dev);
    ex.run(cb);
    vogl_gl_check("execute_command_buffer");
}

bool vogl_query_result(VoglQueryPool* pool, uint32_t index, bool wait, uint64_t* value) {
    if (index >= pool->count || !pool->issued[index] || !pool->ids[index]) return false;
    GLuint avail = 0;
    glGetQueryObjectuiv(pool->ids[index], GL_QUERY_RESULT_AVAILABLE, &avail);
    if (!avail && !wait) return false;
    GLuint64 v = 0;
    glGetQueryObjectui64v(pool->ids[index], GL_QUERY_RESULT, &v);
    *value = v;
    return true;
}
