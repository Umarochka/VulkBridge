#include <mutex>
#include <set>
// ─────────────────────────────────────────────────────────────────────────────
// pipeline.cpp — descriptor set layout/pool/set, pipeline layout, graphics &
//                compute pipeline, pipeline cache, render pass, framebuffer.
// ─────────────────────────────────────────────────────────────────────────────

#include "gl_context.hpp"
#include "formats.hpp"
#include "gl_enums.hpp"
#include "shader.hpp"

// ═════════════════════════════════════════════════════════════════════════════
// Descriptor set layout
// ═════════════════════════════════════════════════════════════════════════════

VkResult VKAPI_CALL vogl_CreateDescriptorSetLayout(
    VkDevice device, const VkDescriptorSetLayoutCreateInfo* pInfo,
    const VkAllocationCallbacks*, VkDescriptorSetLayout* pLayout)
{
    vogl_log_call(__func__);
    if (!device || !pInfo || !pLayout) return VK_ERROR_INITIALIZATION_FAILED;
    auto* l = new (std::nothrow) VoglDescriptorSetLayout();
    if (!l) return VK_ERROR_OUT_OF_HOST_MEMORY;
    for (uint32_t i = 0; i < pInfo->bindingCount; ++i) {
        const auto& b = pInfo->pBindings[i];
        VoglBindingInfo bi;
        bi.binding = b.binding;
        bi.type = b.descriptorType;
        bi.count = b.descriptorCount;
        bi.stages = b.stageFlags;
        if (b.pImmutableSamplers &&
            (b.descriptorType == VK_DESCRIPTOR_TYPE_SAMPLER ||
             b.descriptorType == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER)) {
            for (uint32_t k = 0; k < b.descriptorCount; ++k)
                bi.immutable_samplers.push_back(vogl_from<VoglSampler>(b.pImmutableSamplers[k]));
        }
        if (vogl_desc_is_dynamic(b.descriptorType)) l->dynamic_count += b.descriptorCount;
        l->bindings.push_back(std::move(bi));
    }
    std::sort(l->bindings.begin(), l->bindings.end(),
              [](const VoglBindingInfo& a, const VoglBindingInfo& b) { return a.binding < b.binding; });
    *pLayout = vogl_to<VkDescriptorSetLayout>(l);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_DestroyDescriptorSetLayout(VkDevice, VkDescriptorSetLayout layout, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    delete vogl_from<VoglDescriptorSetLayout>(layout);
}

// ═════════════════════════════════════════════════════════════════════════════
// Pipeline layout — назначение плоских GL-слотов
// ═════════════════════════════════════════════════════════════════════════════

VkResult VKAPI_CALL vogl_CreatePipelineLayout(
    VkDevice device, const VkPipelineLayoutCreateInfo* pInfo,
    const VkAllocationCallbacks*, VkPipelineLayout* pLayout)
{
    vogl_log_call(__func__);
    if (!device || !pInfo || !pLayout) return VK_ERROR_INITIALIZATION_FAILED;
    auto* dev = vogl_from<VoglDevice>(device);
    const auto& caps = dev->physical->caps;

    auto* l = new (std::nothrow) VoglPipelineLayout();
    if (!l) return VK_ERROR_OUT_OF_HOST_MEMORY;

    uint32_t ubo = 0, ssbo = 0, tex = 0, img = 0;
    for (uint32_t s = 0; s < pInfo->setLayoutCount; ++s) {
        auto* sl = vogl_from<VoglDescriptorSetLayout>(pInfo->pSetLayouts[s]);
        l->sets.push_back(sl);
        std::vector<int32_t> bases;
        if (sl) {
            for (const auto& b : sl->bindings) {
                int32_t base = -1;
                switch (vogl_desc_class(b.type)) {
                case VoglDescClass::Ubo:     base = static_cast<int32_t>(ubo);  ubo  += b.count; break;
                case VoglDescClass::Ssbo:    base = static_cast<int32_t>(ssbo); ssbo += b.count; break;
                case VoglDescClass::Texture: base = static_cast<int32_t>(tex);  tex  += b.count; break;
                case VoglDescClass::Image:   base = static_cast<int32_t>(img);  img  += b.count; break;
                default: break;
                }
                bases.push_back(base);
            }
        }
        l->gl_base.push_back(std::move(bases));
    }
    {   // Двойники UBO в пространстве SSBO (после всех настоящих SSBO).
        uint32_t alias_next = ssbo;
        for (auto* sl : l->sets) {
            std::vector<int32_t> aliases;
            if (sl) {
                for (const auto& b : sl->bindings) {
                    if (vogl_desc_class(b.type) == VoglDescClass::Ubo) {
                        aliases.push_back(static_cast<int32_t>(alias_next));
                        alias_next += b.count;
                    } else {
                        aliases.push_back(-1);
                    }
                }
            }
            l->gl_ubo_alias.push_back(std::move(aliases));
        }
        l->ubo_alias_total = alias_next - ssbo;
    }
    for (uint32_t i = 0; i < pInfo->pushConstantRangeCount; ++i) {
        l->push_ranges.push_back(pInfo->pPushConstantRanges[i]);
        l->push_size = std::max(l->push_size,
                                pInfo->pPushConstantRanges[i].offset + pInfo->pPushConstantRanges[i].size);
    }
    l->pc_ubo_binding = ubo;      // push constants — последний UBO-слот
    l->next_ubo = ubo + 1;
    l->next_ssbo = ssbo;
    l->next_texture_unit = tex;
    l->next_image_unit = img;

    if (static_cast<GLint>(l->next_ubo) > caps.max_ubo_bindings ||
        static_cast<GLint>(ssbo) > caps.max_ssbo_bindings ||
        static_cast<GLint>(img) > caps.max_image_units ||
        static_cast<GLint>(tex) > caps.max_combined_tex_units) {
        vogl_log_warn("PipelineLayout превышает лимиты GL: ubo=%u/%d ssbo=%u/%d tex=%u/%d img=%u/%d",
                      l->next_ubo, caps.max_ubo_bindings, ssbo, caps.max_ssbo_bindings,
                      tex, caps.max_combined_tex_units, img, caps.max_image_units);
        delete l;
        return VK_ERROR_TOO_MANY_OBJECTS;
    }
    *pLayout = vogl_to<VkPipelineLayout>(l);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_DestroyPipelineLayout(VkDevice, VkPipelineLayout layout, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    delete vogl_from<VoglPipelineLayout>(layout);
}

// ═════════════════════════════════════════════════════════════════════════════
// Descriptor pool / sets
// ═════════════════════════════════════════════════════════════════════════════

VkResult VKAPI_CALL vogl_CreateDescriptorPool(
    VkDevice device, const VkDescriptorPoolCreateInfo* pInfo,
    const VkAllocationCallbacks*, VkDescriptorPool* pPool)
{
    vogl_log_call(__func__);
    if (!device || !pInfo || !pPool) return VK_ERROR_INITIALIZATION_FAILED;
    auto* p = new (std::nothrow) VoglDescriptorPool();
    if (!p) return VK_ERROR_OUT_OF_HOST_MEMORY;
    p->flags = pInfo->flags;
    p->max_sets = pInfo->maxSets;
    *pPool = vogl_to<VkDescriptorPool>(p);
    return VK_SUCCESS;
}

static void pool_clear(VoglDescriptorPool* p) {
    for (auto* s : p->sets) delete s;
    p->sets.clear();
}

void VKAPI_CALL vogl_DestroyDescriptorPool(VkDevice, VkDescriptorPool pool, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    if (!pool) return;
    auto* p = vogl_from<VoglDescriptorPool>(pool);
    pool_clear(p);
    delete p;
}

VkResult VKAPI_CALL vogl_ResetDescriptorPool(VkDevice, VkDescriptorPool pool, VkDescriptorPoolResetFlags) {
    vogl_log_call(__func__);
    if (pool) pool_clear(vogl_from<VoglDescriptorPool>(pool));
    return VK_SUCCESS;
}

VkResult VKAPI_CALL vogl_AllocateDescriptorSets(
    VkDevice, const VkDescriptorSetAllocateInfo* pInfo, VkDescriptorSet* pSets)
{
    vogl_log_call(__func__);
    if (!pInfo || !pSets) return VK_ERROR_INITIALIZATION_FAILED;
    auto* pool = vogl_from<VoglDescriptorPool>(pInfo->descriptorPool);
    if (pool->sets.size() + pInfo->descriptorSetCount > pool->max_sets) {
        for (uint32_t i = 0; i < pInfo->descriptorSetCount; ++i) pSets[i] = VK_NULL_HANDLE;
        return VK_ERROR_OUT_OF_POOL_MEMORY;
    }
    for (uint32_t i = 0; i < pInfo->descriptorSetCount; ++i) {
        auto* layout = vogl_from<VoglDescriptorSetLayout>(pInfo->pSetLayouts[i]);
        auto* s = new (std::nothrow) VoglDescriptorSet();
        if (!s) {
            for (uint32_t k = 0; k < i; ++k) { pool->sets.pop_back(); delete vogl_from<VoglDescriptorSet>(pSets[k]); pSets[k] = VK_NULL_HANDLE; }
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
        s->layout = layout;
        s->pool = pool;
        s->slots.resize(layout->bindings.size());
        for (size_t b = 0; b < layout->bindings.size(); ++b) {
            s->slots[b].resize(layout->bindings[b].count);
            for (auto& d : s->slots[b]) d.type = layout->bindings[b].type;
        }
        pool->sets.push_back(s);
        pSets[i] = vogl_to<VkDescriptorSet>(s);
    }
    return VK_SUCCESS;
}

VkResult VKAPI_CALL vogl_FreeDescriptorSets(
    VkDevice, VkDescriptorPool pool, uint32_t count, const VkDescriptorSet* pSets)
{
    vogl_log_call(__func__);
    auto* p = vogl_from<VoglDescriptorPool>(pool);
    for (uint32_t i = 0; i < count; ++i) {
        auto* s = vogl_from<VoglDescriptorSet>(pSets[i]);
        auto it = std::find(p->sets.begin(), p->sets.end(), s);
        if (it != p->sets.end()) p->sets.erase(it);
        delete s;
    }
    return VK_SUCCESS;
}

// Найти слот (binding, element), с переходом на следующие binding’и при переполнении.
static VoglDescriptor* slot_at(VoglDescriptorSet* set, uint32_t binding, uint32_t element) {
    int idx = set->layout->index_of(binding);
    if (idx < 0) return nullptr;
    size_t i = static_cast<size_t>(idx);
    while (i < set->slots.size() && element >= set->slots[i].size()) {
        element -= static_cast<uint32_t>(set->slots[i].size());
        ++i;
    }
    if (i >= set->slots.size()) return nullptr;
    return &set->slots[i][element];
}

void VKAPI_CALL vogl_UpdateDescriptorSets(
    VkDevice, uint32_t writeCount, const VkWriteDescriptorSet* pWrites,
    uint32_t copyCount, const VkCopyDescriptorSet* pCopies)
{
    vogl_log_call(__func__);
    for (uint32_t w = 0; w < writeCount; ++w) {
        const VkWriteDescriptorSet& wr = pWrites[w];
        auto* set = vogl_from<VoglDescriptorSet>(wr.dstSet);
        for (uint32_t i = 0; i < wr.descriptorCount; ++i) {
            VoglDescriptor* d = slot_at(set, wr.dstBinding, wr.dstArrayElement + i);
            if (!d) { vogl_log_warn("UpdateDescriptorSets: binding %u вне layout", wr.dstBinding); break; }
            *d = VoglDescriptor{};
            d->type = wr.descriptorType;
            switch (wr.descriptorType) {
            case VK_DESCRIPTOR_TYPE_SAMPLER:
            case VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:
            case VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
            case VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:
            case VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT:
                d->sampler = vogl_from<VoglSampler>(wr.pImageInfo[i].sampler);
                d->view = vogl_from<VoglImageView>(wr.pImageInfo[i].imageView);
                break;
            case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
            case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:
            case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC:
            case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC:
                d->buffer = vogl_from<VoglBuffer>(wr.pBufferInfo[i].buffer);
                d->offset = wr.pBufferInfo[i].offset;
                d->range = wr.pBufferInfo[i].range;
                break;
            case VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER:
            case VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER:
                d->bview = vogl_from<VoglBufferView>(wr.pTexelBufferView[i]);
                break;
            default: break;
            }
        }
    }
    for (uint32_t c = 0; c < copyCount; ++c) {
        const VkCopyDescriptorSet& cp = pCopies[c];
        auto* src = vogl_from<VoglDescriptorSet>(cp.srcSet);
        auto* dst = vogl_from<VoglDescriptorSet>(cp.dstSet);
        for (uint32_t i = 0; i < cp.descriptorCount; ++i) {
            VoglDescriptor* s = slot_at(src, cp.srcBinding, cp.srcArrayElement + i);
            VoglDescriptor* d = slot_at(dst, cp.dstBinding, cp.dstArrayElement + i);
            if (s && d) *d = *s;
        }
    }
}

// ═════════════════════════════════════════════════════════════════════════════
// Pipeline cache (заглушка: программы GL не сериализуются)
// ═════════════════════════════════════════════════════════════════════════════

struct VoglPipelineCache { int unused = 0; };

VkResult VKAPI_CALL vogl_CreatePipelineCache(
    VkDevice, const VkPipelineCacheCreateInfo*, const VkAllocationCallbacks*, VkPipelineCache* p)
{
    vogl_log_call(__func__);
    if (!p) return VK_ERROR_INITIALIZATION_FAILED;
    *p = vogl_to<VkPipelineCache>(new VoglPipelineCache());
    return VK_SUCCESS;
}
void VKAPI_CALL vogl_DestroyPipelineCache(VkDevice, VkPipelineCache c, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    delete vogl_from<VoglPipelineCache>(c);
}
VkResult VKAPI_CALL vogl_GetPipelineCacheData(VkDevice, VkPipelineCache, size_t* pSize, void*) {
    vogl_log_call(__func__);
    if (pSize) *pSize = 0;
    return VK_SUCCESS;
}
VkResult VKAPI_CALL vogl_MergePipelineCaches(VkDevice, VkPipelineCache, uint32_t, const VkPipelineCache*) {
    vogl_log_call(__func__);
    return VK_SUCCESS;
}

// ═════════════════════════════════════════════════════════════════════════════
// Pipelines
// ═════════════════════════════════════════════════════════════════════════════

namespace {

GLenum gl_polygon_mode(VkPolygonMode m) {
    switch (m) {
    case VK_POLYGON_MODE_LINE:  return GL_LINE;
    case VK_POLYGON_MODE_POINT: return GL_POINT;
    default:                    return GL_FILL;
    }
}

void fill_stencil(VoglStencilFace& f, const VkStencilOpState& s) {
    f.fail = vogl_gl_stencil_op(s.failOp);
    f.pass = vogl_gl_stencil_op(s.passOp);
    f.depth_fail = vogl_gl_stencil_op(s.depthFailOp);
    f.func = vogl_gl_compare_op(s.compareOp);
    f.compare_mask = s.compareMask;
    f.write_mask = s.writeMask;
    f.reference = s.reference;
}

void fill_fixed_state(VoglPipeline* pl, const VkGraphicsPipelineCreateInfo& ci) {
    VoglFixedState& fs = pl->fs;

    if (ci.pDynamicState) {
        for (uint32_t i = 0; i < ci.pDynamicState->dynamicStateCount; ++i) {
            switch (ci.pDynamicState->pDynamicStates[i]) {
            case VK_DYNAMIC_STATE_VIEWPORT:             pl->dynamic_mask |= VOGL_DYN_VIEWPORT; break;
            case VK_DYNAMIC_STATE_SCISSOR:              pl->dynamic_mask |= VOGL_DYN_SCISSOR; break;
            case VK_DYNAMIC_STATE_LINE_WIDTH:           pl->dynamic_mask |= VOGL_DYN_LINE_WIDTH; break;
            case VK_DYNAMIC_STATE_DEPTH_BIAS:           pl->dynamic_mask |= VOGL_DYN_DEPTH_BIAS; break;
            case VK_DYNAMIC_STATE_BLEND_CONSTANTS:      pl->dynamic_mask |= VOGL_DYN_BLEND_CONST; break;
            case VK_DYNAMIC_STATE_DEPTH_BOUNDS:         pl->dynamic_mask |= VOGL_DYN_DEPTH_BOUNDS; break;
            case VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK: pl->dynamic_mask |= VOGL_DYN_STENCIL_CMASK; break;
            case VK_DYNAMIC_STATE_STENCIL_WRITE_MASK:   pl->dynamic_mask |= VOGL_DYN_STENCIL_WMASK; break;
            case VK_DYNAMIC_STATE_STENCIL_REFERENCE:    pl->dynamic_mask |= VOGL_DYN_STENCIL_REF; break;
            default: break;
            }
        }
    }

    if (ci.pInputAssemblyState) {
        fs.topology = vogl_gl_topology(ci.pInputAssemblyState->topology);
        fs.prim_restart = ci.pInputAssemblyState->primitiveRestartEnable != VK_FALSE;
    }
    if (ci.pTessellationState) fs.patch_vertices = ci.pTessellationState->patchControlPoints;

    if (ci.pViewportState) {
        const auto* vs = ci.pViewportState;
        if (!(pl->dynamic_mask & VOGL_DYN_VIEWPORT) && vs->pViewports)
            pl->static_viewports.assign(vs->pViewports, vs->pViewports + vs->viewportCount);
        if (!(pl->dynamic_mask & VOGL_DYN_SCISSOR) && vs->pScissors)
            pl->static_scissors.assign(vs->pScissors, vs->pScissors + vs->scissorCount);
    }

    if (ci.pRasterizationState) {
        const auto* rs = ci.pRasterizationState;
        fs.depth_clamp = rs->depthClampEnable != VK_FALSE;
        fs.discard = rs->rasterizerDiscardEnable != VK_FALSE;
        fs.polygon_mode = gl_polygon_mode(rs->polygonMode);
        switch (rs->cullMode) {
        case VK_CULL_MODE_NONE:           fs.cull_mode = 0; break;
        case VK_CULL_MODE_FRONT_BIT:      fs.cull_mode = GL_FRONT; break;
        case VK_CULL_MODE_BACK_BIT:       fs.cull_mode = GL_BACK; break;
        default:                          fs.cull_mode = GL_FRONT_AND_BACK; break;
        }
        // ВАЖНО: порядок обхода инвертирован. Vulkan и GL после нашей
        // трансляции дают один и тот же индекс строки для одной и той же NDC y,
        // но ориентация «против часовой» в Vulkan определяется для картинки с
        // началом сверху, в GL — для картинки с началом снизу: зеркальные
        // системы, поэтому CCW(Vulkan) == CW(GL).
        fs.front_face = rs->frontFace == VK_FRONT_FACE_COUNTER_CLOCKWISE ? GL_CW : GL_CCW;
        fs.depth_bias = rs->depthBiasEnable != VK_FALSE;
        fs.bias_const = rs->depthBiasConstantFactor;
        fs.bias_clamp = rs->depthBiasClamp;
        fs.bias_slope = rs->depthBiasSlopeFactor;
        fs.line_width = rs->lineWidth;
    }

    if (ci.pMultisampleState) {
        const auto* ms = ci.pMultisampleState;
        fs.sample_shading = ms->sampleShadingEnable != VK_FALSE;
        fs.min_sample_shading = ms->minSampleShading;
        fs.alpha_to_coverage = ms->alphaToCoverageEnable != VK_FALSE;
        fs.alpha_to_one = ms->alphaToOneEnable != VK_FALSE;
        if (ms->pSampleMask) {
            fs.has_sample_mask = true;
            fs.sample_mask = ms->pSampleMask[0];
        }
    }

    if (ci.pDepthStencilState) {
        const auto* ds = ci.pDepthStencilState;
        fs.depth_test = ds->depthTestEnable != VK_FALSE;
        fs.depth_write = ds->depthWriteEnable != VK_FALSE;
        fs.depth_func = vogl_gl_compare_op(ds->depthCompareOp);
        fs.stencil_test = ds->stencilTestEnable != VK_FALSE;
        fill_stencil(fs.front, ds->front);
        fill_stencil(fs.back, ds->back);
    }

    if (ci.pColorBlendState) {
        const auto* cb = ci.pColorBlendState;
        fs.attachment_count = std::min<uint32_t>(cb->attachmentCount, 8);
        for (uint32_t i = 0; i < fs.attachment_count; ++i) {
            const auto& a = cb->pAttachments[i];
            auto& o = fs.att[i];
            o.enable = a.blendEnable != VK_FALSE;
            o.write_mask = static_cast<uint8_t>(a.colorWriteMask & 0xF);
            o.src_rgb = vogl_gl_blend_factor(a.srcColorBlendFactor);
            o.dst_rgb = vogl_gl_blend_factor(a.dstColorBlendFactor);
            o.op_rgb = vogl_gl_blend_op(a.colorBlendOp);
            o.src_a = vogl_gl_blend_factor(a.srcAlphaBlendFactor);
            o.dst_a = vogl_gl_blend_factor(a.dstAlphaBlendFactor);
            o.op_a = vogl_gl_blend_op(a.alphaBlendOp);
        }
        for (int i = 0; i < 4; ++i) fs.blend_const[i] = cb->blendConstants[i];
        fs.logic_op_enable = cb->logicOpEnable != VK_FALSE;
        fs.logic_op = vogl_gl_logic_op(cb->logicOp);
    }
}

// VAO со всеми атрибутами (формат/привязка/делитель).
GLuint build_vao(VoglPipeline* pl, const VkPipelineVertexInputStateCreateInfo* vi) {
    GLuint vao = 0;
    glCreateVertexArrays(1, &vao);
    if (!vi) return vao;
    for (uint32_t i = 0; i < vi->vertexBindingDescriptionCount; ++i) {
        const auto& b = vi->pVertexBindingDescriptions[i];
        pl->vertex_bindings.push_back(b);
        glVertexArrayBindingDivisor(vao, b.binding, b.inputRate == VK_VERTEX_INPUT_RATE_INSTANCE ? 1 : 0);
    }
    for (uint32_t i = 0; i < vi->vertexAttributeDescriptionCount; ++i) {
        const auto& a = vi->pVertexAttributeDescriptions[i];
        const VoglVertexFormat vf = vogl_vertex_format(a.format);
        if (!vf.valid) {
            vogl_log_warn("Вершинный формат %d не поддерживается", static_cast<int>(a.format));
            continue;
        }
        glEnableVertexArrayAttrib(vao, a.location);
        if (vf.integer)
            glVertexArrayAttribIFormat(vao, a.location, vf.size, vf.type, a.offset);
        else
            glVertexArrayAttribFormat(vao, a.location, vf.size, vf.type, vf.normalized, a.offset);
        glVertexArrayAttribBinding(vao, a.location, a.binding);
    }
    return vao;
}


// ── Трансляция стадий с запасным путём UBO→SSBO ──────────────────────────
// Блок, который SPIRV-Cross не может выразить в std140/std430/scalar («Buffer block cannot
// be expressed ...»), переводится в storage-блок (spirv_ubo_to_ssbo.hpp). Решение принимается
// для pipeline ЦЕЛИКОМ: все UBO всех стадий становятся SSBO со слотами-двойниками
// (VoglPipelineLayout::gl_ubo_alias), поэтому привязка не расходится между стадиями.
struct TranslateCache {
    std::mutex mx;
    std::set<std::pair<uint64_t, std::string>> failed;      // модуль+точка входа, не транслируемые вовсе
    std::set<std::pair<uint64_t, std::string>> need_ssbo;   // модули, которым нужен UBO→SSBO
    std::set<std::string> warned;
};
TranslateCache& tcache() { static TranslateCache c; return c; }

using StageKey = std::pair<uint64_t, std::string>;
StageKey stage_key(const VkPipelineShaderStageCreateInfo& st) {
    return {reinterpret_cast<uint64_t>(st.module), std::string(st.pName ? st.pName : "main")};
}

bool is_block_inexpressible(const std::string& e) {
    return e.find("cannot be expressed") != std::string::npos;
}

// Транслирует стадии. *retry_as_ssbo = true: нужна повторная попытка в режиме UBO→SSBO.
bool translate_stages(const VkPipelineShaderStageCreateInfo* st, uint32_t n, VoglTranslateContext& tctx,
                      std::vector<VoglStageSource>* sources, std::string* err, bool* retry_as_ssbo,
                      const char* who)
{
    TranslateCache& c = tcache();
    for (uint32_t s = 0; s < n; ++s) {
        const StageKey key = stage_key(st[s]);
        bool known_bad;
        { std::lock_guard<std::mutex> g(c.mx); known_bad = c.failed.count(key) != 0; }
        VoglStageSource src;
        if (known_bad) { *err = "трансляция этого модуля уже не удавалась"; return false; }
        if (!vogl_translate_stage(st[s], tctx, &src, err)) {
            if (!tctx.ubo_as_ssbo && is_block_inexpressible(*err)) { *retry_as_ssbo = true; return false; }
            std::lock_guard<std::mutex> g(c.mx);
            c.failed.insert(key);
            if (c.warned.insert(*err).second)
                vogl_log_warn("%s: трансляция шейдера не удалась%s (это сообщение один раз): %s", who,
                              tctx.ubo_as_ssbo ? " даже после UBO→SSBO" : "", err->c_str());
            return false;
        }
        sources->push_back(std::move(src));
    }
    return true;
}

// Полная трансляция pipeline: сначала обычный режим (или сразу UBO→SSBO для модулей,
// которым он уже требовался), при «Buffer block cannot be expressed» — повтор в режиме UBO→SSBO.
bool translate_pipeline(const VkPipelineShaderStageCreateInfo* st, uint32_t n, VoglTranslateContext& tctx,
                        std::vector<VoglTexPair>* pairs, std::vector<VoglStageSource>* sources,
                        std::string* err, const char* who)
{
    TranslateCache& c = tcache();
    bool as_ssbo = false;
    { std::lock_guard<std::mutex> g(c.mx); for (uint32_t s = 0; s < n; ++s) as_ssbo |= c.need_ssbo.count(stage_key(st[s])) != 0; }

    for (int attempt = 0; attempt < 2; ++attempt) {
        tctx.ubo_as_ssbo = as_ssbo;
        pairs->clear(); sources->clear(); err->clear();
        bool retry = false;
        if (translate_stages(st, n, tctx, sources, err, &retry, who)) break;
        if (!retry || as_ssbo) return false;
        as_ssbo = true;
    }
    if (!as_ssbo) return true;

    // Режим UBO→SSBO: проверяем, что он реализуем на этом драйвере.
    const VoglPipelineLayout* L = tctx.layout;
    const VoglGLCaps& caps = *tctx.caps;
    uint32_t total_blocks = 0;
    for (const auto& s : *sources) total_blocks += s.storage_blocks;
    if (!L || static_cast<GLint>(L->next_ssbo + L->ubo_alias_total) > caps.max_ssbo_bindings) {
        *err = "UBO→SSBO невозможно: слотов SSBO нужно " + std::to_string(L ? L->next_ssbo + L->ubo_alias_total : 0) +
               ", лимит драйвера " + std::to_string(caps.max_ssbo_bindings);
        return false;
    }
    if (caps.max_combined_ssbos > 0 && static_cast<GLint>(total_blocks) > caps.max_combined_ssbos) {
        *err = "UBO→SSBO невозможно: storage-блоков во всех стадиях " + std::to_string(total_blocks) +
               ", лимит MAX_COMBINED_SHADER_STORAGE_BLOCKS=" + std::to_string(caps.max_combined_ssbos);
        return false;
    }
    if (caps.ssbo_align > caps.ubo_align || caps.ubo_align % caps.ssbo_align != 0) {
        *err = "UBO→SSBO невозможно: выравнивание смещений SSBO (" + std::to_string(caps.ssbo_align) +
               ") строже, чем UBO (" + std::to_string(caps.ubo_align) + ")";
        return false;
    }
    {
        std::lock_guard<std::mutex> g(c.mx);
        for (uint32_t s = 0; s < n; ++s) c.need_ssbo.insert(stage_key(st[s]));
        if (c.warned.insert("ubo2ssbo-info").second)
            vogl_log_info("%s: часть uniform-блоков не выражается в std140 — pipeline использует UBO→SSBO "
                          "(это сообщение один раз)", who);
    }
    return true;
}

} // namespace

VkResult VKAPI_CALL vogl_CreateGraphicsPipelines(
    VkDevice device, VkPipelineCache, uint32_t count,
    const VkGraphicsPipelineCreateInfo* pInfos, const VkAllocationCallbacks*,
    VkPipeline* pPipelines)
{
    vogl_log_call(__func__);
    if (!device || !pInfos || !pPipelines) return VK_ERROR_INITIALIZATION_FAILED;
    auto* dev = vogl_from<VoglDevice>(device);
    VoglGLScope scope(dev);
    if (!scope.ok()) return VK_ERROR_DEVICE_LOST;

    VkResult overall = VK_SUCCESS;
    for (uint32_t n = 0; n < count; ++n) {
        const VkGraphicsPipelineCreateInfo& ci = pInfos[n];
        pPipelines[n] = VK_NULL_HANDLE;

        auto* layout = vogl_from<VoglPipelineLayout>(ci.layout);
        std::vector<VoglTexPair> pairs;
        VoglTranslateContext tctx{layout, &dev->physical->caps, &pairs};
        {
            bool has_vs = false, has_tess_geom = false;
            for (uint32_t s = 0; s < ci.stageCount; ++s) {
                const VkShaderStageFlagBits st = ci.pStages[s].stage;
                if (st == VK_SHADER_STAGE_VERTEX_BIT) has_vs = true;
                if (st == VK_SHADER_STAGE_GEOMETRY_BIT || st == VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT ||
                    st == VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT) has_tess_geom = true;
            }
            tctx.inject_flip_y = has_vs && !has_tess_geom;
        }
        std::vector<VoglStageSource> sources;
        std::string err;
        bool ok = translate_pipeline(ci.pStages, ci.stageCount, tctx, &pairs, &sources, &err,
                                     "CreateGraphicsPipelines");
        std::string log;
        GLuint program = 0;
        if (ok) {
            program = vogl_link_program(sources, &log);
            if (!program) {
                vogl_log_warn("CreateGraphicsPipelines: %s", log.c_str());
                ok = false;
            }
        }
        if (!ok) { overall = VK_ERROR_INITIALIZATION_FAILED; continue; }

        auto* pl = new VoglPipeline();
        pl->compute = false;
        pl->program = program;
        pl->layout = layout;
        pl->render_pass = vogl_from<VoglRenderPass>(ci.renderPass);
        pl->subpass = ci.subpass;
        pl->pairs = std::move(pairs);
        pl->ubo_as_ssbo = tctx.ubo_as_ssbo;
        for (const auto& s : sources) pl->uses_push_constants |= s.uses_push_constants;
        fill_fixed_state(pl, ci);
        pl->vao = build_vao(pl, ci.pVertexInputState);
        pl->base_instance_loc = glGetUniformLocation(program, "SPIRV_Cross_BaseInstance");
        pl->flip_y_loc = glGetUniformLocation(program, "vogl_flip_y");
        vogl_gl_check("CreateGraphicsPipelines");
        pPipelines[n] = vogl_to<VkPipeline>(pl);
    }
    return overall;
}

VkResult VKAPI_CALL vogl_CreateComputePipelines(
    VkDevice device, VkPipelineCache, uint32_t count,
    const VkComputePipelineCreateInfo* pInfos, const VkAllocationCallbacks*,
    VkPipeline* pPipelines)
{
    vogl_log_call(__func__);
    if (!device || !pInfos || !pPipelines) return VK_ERROR_INITIALIZATION_FAILED;
    auto* dev = vogl_from<VoglDevice>(device);
    VoglGLScope scope(dev);
    if (!scope.ok()) return VK_ERROR_DEVICE_LOST;

    VkResult overall = VK_SUCCESS;
    for (uint32_t n = 0; n < count; ++n) {
        const VkComputePipelineCreateInfo& ci = pInfos[n];
        pPipelines[n] = VK_NULL_HANDLE;
        auto* layout = vogl_from<VoglPipelineLayout>(ci.layout);
        std::vector<VoglTexPair> pairs;
        VoglTranslateContext tctx{layout, &dev->physical->caps, &pairs};
        std::vector<VoglStageSource> csrc;
        std::string err, log;
        if (!translate_pipeline(&ci.stage, 1, tctx, &pairs, &csrc, &err, "CreateComputePipelines")) {
            overall = VK_ERROR_INITIALIZATION_FAILED;
            continue;
        }
        VoglStageSource& src = csrc[0];
        GLuint program = vogl_link_program({src}, &log);
        if (!program) {
            vogl_log_warn("CreateComputePipelines: %s", log.c_str());
            overall = VK_ERROR_INITIALIZATION_FAILED;
            continue;
        }
        auto* pl = new VoglPipeline();
        pl->compute = true;
        pl->program = program;
        pl->layout = layout;
        pl->pairs = std::move(pairs);
        pl->uses_push_constants = src.uses_push_constants;
        pl->ubo_as_ssbo = tctx.ubo_as_ssbo;
        vogl_gl_check("CreateComputePipelines");
        pPipelines[n] = vogl_to<VkPipeline>(pl);
    }
    return overall;
}

void VKAPI_CALL vogl_DestroyPipeline(VkDevice device, VkPipeline pipeline, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    if (!device || !pipeline) return;
    auto* pl = vogl_from<VoglPipeline>(pipeline);
    {
        VoglGLScope scope(vogl_from<VoglDevice>(device));
        if (scope.ok()) {
            if (pl->program) glDeleteProgram(pl->program);
            if (pl->vao) glDeleteVertexArrays(1, &pl->vao);
        }
    }
    delete pl;
}

// ═════════════════════════════════════════════════════════════════════════════
// Render pass
// ═════════════════════════════════════════════════════════════════════════════

VkResult VKAPI_CALL vogl_CreateRenderPass(
    VkDevice device, const VkRenderPassCreateInfo* pInfo,
    const VkAllocationCallbacks*, VkRenderPass* pRenderPass)
{
    vogl_log_call(__func__);
    if (!device || !pInfo || !pRenderPass) return VK_ERROR_INITIALIZATION_FAILED;
    auto* rp = new (std::nothrow) VoglRenderPass();
    if (!rp) return VK_ERROR_OUT_OF_HOST_MEMORY;
    for (uint32_t i = 0; i < pInfo->attachmentCount; ++i) {
        const auto& a = pInfo->pAttachments[i];
        VoglAttachmentDesc d;
        d.format = a.format;
        d.samples = static_cast<uint32_t>(a.samples);
        d.load_op = a.loadOp;
        d.store_op = a.storeOp;
        d.stencil_load_op = a.stencilLoadOp;
        d.stencil_store_op = a.stencilStoreOp;
        rp->attachments.push_back(d);
    }
    for (uint32_t i = 0; i < pInfo->subpassCount; ++i) {
        const auto& s = pInfo->pSubpasses[i];
        VoglSubpass sp;
        for (uint32_t k = 0; k < s.inputAttachmentCount; ++k) sp.inputs.push_back(s.pInputAttachments[k].attachment);
        for (uint32_t k = 0; k < s.colorAttachmentCount; ++k) sp.colors.push_back(s.pColorAttachments[k].attachment);
        if (s.pResolveAttachments)
            for (uint32_t k = 0; k < s.colorAttachmentCount; ++k) sp.resolves.push_back(s.pResolveAttachments[k].attachment);
        if (s.pDepthStencilAttachment) sp.depth = s.pDepthStencilAttachment->attachment;
        rp->subpasses.push_back(std::move(sp));
    }
    *pRenderPass = vogl_to<VkRenderPass>(rp);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_DestroyRenderPass(VkDevice, VkRenderPass rp, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    delete vogl_from<VoglRenderPass>(rp);
}

void VKAPI_CALL vogl_GetRenderAreaGranularity(VkDevice, VkRenderPass, VkExtent2D* p) {
    vogl_log_call(__func__);
    if (p) *p = {1, 1};
}

// ═════════════════════════════════════════════════════════════════════════════
// Framebuffer
// ═════════════════════════════════════════════════════════════════════════════

VkResult VKAPI_CALL vogl_CreateFramebuffer(
    VkDevice device, const VkFramebufferCreateInfo* pInfo,
    const VkAllocationCallbacks*, VkFramebuffer* pFb)
{
    vogl_log_call(__func__);
    if (!device || !pInfo || !pFb) return VK_ERROR_INITIALIZATION_FAILED;
    auto* fb = new (std::nothrow) VoglFramebuffer();
    if (!fb) return VK_ERROR_OUT_OF_HOST_MEMORY;
    fb->dev = vogl_from<VoglDevice>(device);
    fb->width = pInfo->width;
    fb->height = pInfo->height;
    fb->layers = pInfo->layers;
    int color = 0;
    for (uint32_t i = 0; i < pInfo->attachmentCount; ++i) {
        auto* v = vogl_from<VoglImageView>(pInfo->pAttachments[i]);
        fb->views.push_back(v);
        const uint32_t f = v->fi ? v->fi->flags : 0;
        if (f & (FMT_DEPTH | FMT_STENCIL)) {
            GLenum a = GL_DEPTH_STENCIL_ATTACHMENT;
            if ((f & FMT_DEPTH) && !(f & FMT_STENCIL)) a = GL_DEPTH_ATTACHMENT;
            else if (!(f & FMT_DEPTH) && (f & FMT_STENCIL)) a = GL_STENCIL_ATTACHMENT;
            fb->gl_attachment.push_back(a);
            fb->color_index.push_back(-1);
        } else {
            fb->gl_attachment.push_back(static_cast<GLenum>(GL_COLOR_ATTACHMENT0 + color));
            fb->color_index.push_back(color);
            ++color;
        }
    }
    *pFb = vogl_to<VkFramebuffer>(fb);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_DestroyFramebuffer(VkDevice device, VkFramebuffer framebuffer, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    if (!device || !framebuffer) return;
    auto* fb = vogl_from<VoglFramebuffer>(framebuffer);
    if (fb->fbo) {
        VoglGLScope scope(vogl_from<VoglDevice>(device));
        if (scope.ok()) glDeleteFramebuffers(1, &fb->fbo);
    }
    delete fb;
}
