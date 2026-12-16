// ─────────────────────────────────────────────────────────────────────────────
// shader.cpp — VkShaderModule и трансляция SPIR-V → GLSL через SPIRV-Cross.
//
// Принципы:
//   * descriptor set/binding Vulkan переписываются в плоские GL binding’и по
//     схеме, заданной VkPipelineLayout (см. pipeline.cpp);
//   * раздельные image + sampler объединяются SPIRV-Cross в combined sampler,
//     каждой паре назначается GL texture unit;
//   * push constants эмулируются как uniform block (последний UBO-слот);
//   * Vulkan-семантика глубины [0,1] обеспечивается glClipControl, поэтому
//     шейдеры не модифицируются.
// ─────────────────────────────────────────────────────────────────────────────

#include "gl_context.hpp"
#include "shader.hpp"
#include "spirv_ubo_to_ssbo.hpp"
#include <spirv_cross/spirv_cross_c.h>
#include <sys/stat.h>

VkResult VKAPI_CALL vogl_CreateShaderModule(
    VkDevice device, const VkShaderModuleCreateInfo* pInfo,
    const VkAllocationCallbacks*, VkShaderModule* pModule)
{
    vogl_log_call(__func__);
    if (!device || !pInfo || !pModule || !pInfo->pCode) return VK_ERROR_INITIALIZATION_FAILED;
    if (pInfo->codeSize == 0 || (pInfo->codeSize % 4) != 0) return VK_ERROR_INVALID_SHADER_NV;
    if (pInfo->pCode[0] != 0x07230203u) {
        vogl_log_warn("CreateShaderModule: неверная magic-константа SPIR-V");
        return VK_ERROR_INVALID_SHADER_NV;
    }
    auto* m = new (std::nothrow) VoglShaderModule();
    if (!m) return VK_ERROR_OUT_OF_HOST_MEMORY;
    m->code.assign(pInfo->pCode, pInfo->pCode + pInfo->codeSize / 4);
    *pModule = vogl_to<VkShaderModule>(m);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_DestroyShaderModule(VkDevice, VkShaderModule module, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    delete vogl_from<VoglShaderModule>(module);
}

// ─────────────────────────────────────────────────────────────────────────────
// Трансляция
// ─────────────────────────────────────────────────────────────────────────────

namespace {

struct SpvcErr {
    std::string text;
};

void spvc_error_cb(void* user, const char* message) {
    static_cast<SpvcErr*>(user)->text = message ? message : "";
}

GLenum gl_stage_of(VkShaderStageFlagBits s) {
    switch (s) {
    case VK_SHADER_STAGE_VERTEX_BIT:                  return GL_VERTEX_SHADER;
    case VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT:    return GL_TESS_CONTROL_SHADER;
    case VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT: return GL_TESS_EVALUATION_SHADER;
    case VK_SHADER_STAGE_GEOMETRY_BIT:                return GL_GEOMETRY_SHADER;
    case VK_SHADER_STAGE_FRAGMENT_BIT:                return GL_FRAGMENT_SHADER;
    case VK_SHADER_STAGE_COMPUTE_BIT:                 return GL_COMPUTE_SHADER;
    default:                                          return 0;
    }
}

SpvExecutionModel exec_model_of(VkShaderStageFlagBits s) {
    switch (s) {
    case VK_SHADER_STAGE_VERTEX_BIT:                  return SpvExecutionModelVertex;
    case VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT:    return SpvExecutionModelTessellationControl;
    case VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT: return SpvExecutionModelTessellationEvaluation;
    case VK_SHADER_STAGE_GEOMETRY_BIT:                return SpvExecutionModelGeometry;
    case VK_SHADER_STAGE_FRAGMENT_BIT:                return SpvExecutionModelFragment;
    default:                                          return SpvExecutionModelGLCompute;
    }
}

const char* stage_name(VkShaderStageFlagBits s) {
    switch (s) {
    case VK_SHADER_STAGE_VERTEX_BIT:                  return "vert";
    case VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT:    return "tesc";
    case VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT: return "tese";
    case VK_SHADER_STAGE_GEOMETRY_BIT:                return "geom";
    case VK_SHADER_STAGE_FRAGMENT_BIT:                return "frag";
    default:                                          return "comp";
    }
}

// Найти binding в layout. Возвращает nullptr, если его нет.
const VoglBindingInfo* find_binding(const VoglPipelineLayout* layout, uint32_t set, uint32_t binding,
                                    int32_t* base = nullptr) {
    if (!layout || set >= layout->sets.size() || !layout->sets[set]) return nullptr;
    const int idx = layout->sets[set]->index_of(binding);
    if (idx < 0) return nullptr;
    if (base) *base = layout->gl_base[set][static_cast<size_t>(idx)];
    return &layout->sets[set]->bindings[static_cast<size_t>(idx)];
}

// SSBO-двойник UBO-дескриптора (см. VoglPipelineLayout::gl_ubo_alias); -1, если его нет.
int32_t ubo_alias_base(const VoglPipelineLayout* layout, uint32_t set, uint32_t binding) {
    if (!layout || set >= layout->sets.size() || !layout->sets[set] || set >= layout->gl_ubo_alias.size()) return -1;
    const int idx = layout->sets[set]->index_of(binding);
    if (idx < 0) return -1;
    return layout->gl_ubo_alias[set][static_cast<size_t>(idx)];
}

GLint stage_ssbo_limit(const VoglGLCaps& c, VkShaderStageFlagBits s) {
    switch (s) {
    case VK_SHADER_STAGE_VERTEX_BIT:                  return c.max_vertex_ssbos;
    case VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT:    return c.max_tess_ctrl_ssbos;
    case VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT: return c.max_tess_eval_ssbos;
    case VK_SHADER_STAGE_GEOMETRY_BIT:                return c.max_geometry_ssbos;
    case VK_SHADER_STAGE_FRAGMENT_BIT:                return c.max_fragment_ssbos;
    default:                                          return c.max_compute_ssbos;
    }
}

void dump_spirv(const char* kind, const std::vector<uint32_t>& code, uint32_t hash) {
    const char* dir = std::getenv("VOGL_DUMP_SHADERS");
    if (!dir || !dir[0] || code.empty()) return;
    mkdir(dir, 0755);
    char path[512];
    std::snprintf(path, sizeof(path), "%s/%08x.%s.spv", dir, hash, kind);
    if (FILE* f = std::fopen(path, "wb")) {
        std::fwrite(code.data(), sizeof(uint32_t), code.size(), f);
        std::fclose(f);
    }
}

uint32_t hash_spirv(const std::vector<uint32_t>& code) {
    uint32_t h = 2166136261u;
    for (uint32_t word : code) {
        for (unsigned i = 0; i < 4; ++i) {
            h ^= static_cast<uint8_t>(word >> (i * 8));
            h *= 16777619u;
        }
    }
    return h;
}

void dump_glsl(const char* kind, const std::string& glsl, uint32_t hash) {
    const char* dir = std::getenv("VOGL_DUMP_SHADERS");
    if (!dir || !dir[0]) return;
    mkdir(dir, 0755);
    char path[512];
    std::snprintf(path, sizeof(path), "%s/%08x.%s.glsl", dir, hash, kind);
    if (FILE* f = std::fopen(path, "w")) {
        std::fwrite(glsl.data(), 1, glsl.size(), f);
        std::fclose(f);
    }
}

} // namespace

bool vogl_translate_stage(const VkPipelineShaderStageCreateInfo& stage,
                          VoglTranslateContext& ctx,
                          VoglStageSource* out, std::string* error)
{
    auto* module = vogl_from<VoglShaderModule>(stage.module);
    const auto vk_stage = stage.stage;
    out->gl_stage = gl_stage_of(vk_stage);
    if (!out->gl_stage) { *error = "неподдерживаемая стадия шейдера"; return false; }

    SpvcErr err;
    spvc_context sctx = nullptr;
    if (spvc_context_create(&sctx) != SPVC_SUCCESS) { *error = "spvc_context_create"; return false; }
    spvc_context_set_error_callback(sctx, spvc_error_cb, &err);

    // UBO → SSBO: блок, не выражаемый в std140, отдаём драйверу как storage-блок.
    std::vector<uint32_t> rewritten;
    const std::vector<uint32_t>* spirv = &module->code;

    auto fail = [&](const char* what) {
        const uint32_t original_hash = hash_spirv(module->code);
        dump_spirv("failed_original", module->code, original_hash);

        if (spirv != &module->code) {
            const uint32_t rewritten_hash = hash_spirv(*spirv);
            dump_spirv("failed_rewritten", *spirv, rewritten_hash);
        }

        *error = std::string(what) +
            " [stage=" + stage_name(vk_stage) +
            ", words=" + std::to_string(module->code.size()) +
            ", hash=" + std::to_string(original_hash) +
            ", ubo_as_ssbo=" + (ctx.ubo_as_ssbo ? "yes" : "no") + "]" +
            (err.text.empty() ? "" : ": " + err.text);

        spvc_context_destroy(sctx);
        return false;
    };

    if (ctx.ubo_as_ssbo) {
        uint32_t converted = 0;
        std::string rerr;
        if (!vogl_spv::rewrite_ubo_to_ssbo(module->code, &rewritten, &converted, &rerr))
            return fail(("переписывание UBO→SSBO: " + rerr).c_str());
        spirv = &rewritten;
        vogl_log_debug("UBO→SSBO: стадия %s, переписано переменных: %u", stage_name(vk_stage), converted);
    }

    spvc_parsed_ir ir = nullptr;
    if (spvc_context_parse_spirv(sctx, spirv->data(), spirv->size(), &ir) != SPVC_SUCCESS)
        return fail("разбор SPIR-V");

    spvc_compiler comp = nullptr;
    if (spvc_context_create_compiler(sctx, SPVC_BACKEND_GLSL, ir, SPVC_CAPTURE_MODE_TAKE_OWNERSHIP, &comp)
        != SPVC_SUCCESS)
        return fail("создание компилятора GLSL");

    if (spvc_compiler_set_entry_point(comp, stage.pName, exec_model_of(vk_stage)) != SPVC_SUCCESS)
        return fail("entry point не найден");

    // ── Опции GLSL ───────────────────────────────────────────────────
    spvc_compiler_options opts = nullptr;
    spvc_compiler_create_compiler_options(comp, &opts);
    const unsigned version = static_cast<unsigned>(std::clamp(ctx.caps->glsl_version, 430, 460));
    spvc_compiler_options_set_uint(opts, SPVC_COMPILER_OPTION_GLSL_VERSION, version);
    spvc_compiler_options_set_bool(opts, SPVC_COMPILER_OPTION_GLSL_ES, SPVC_FALSE);
    spvc_compiler_options_set_bool(opts, SPVC_COMPILER_OPTION_GLSL_VULKAN_SEMANTICS, SPVC_FALSE);
    spvc_compiler_options_set_bool(opts, SPVC_COMPILER_OPTION_GLSL_EMIT_PUSH_CONSTANT_AS_UNIFORM_BUFFER, SPVC_TRUE);
    spvc_compiler_options_set_bool(opts, SPVC_COMPILER_OPTION_GLSL_ENABLE_420PACK_EXTENSION, SPVC_TRUE);
    spvc_compiler_options_set_bool(opts, SPVC_COMPILER_OPTION_GLSL_SUPPORT_NONZERO_BASE_INSTANCE, SPVC_TRUE);
    spvc_compiler_install_compiler_options(comp, opts);

    // ── Specialization constants ─────────────────────────────────────
    if (stage.pSpecializationInfo && stage.pSpecializationInfo->mapEntryCount) {
        const VkSpecializationInfo* si = stage.pSpecializationInfo;
        const spvc_specialization_constant* consts = nullptr;
        size_t n_consts = 0;
        spvc_compiler_get_specialization_constants(comp, &consts, &n_consts);
        for (size_t i = 0; i < n_consts; ++i) {
            for (uint32_t k = 0; k < si->mapEntryCount; ++k) {
                const VkSpecializationMapEntry& e = si->pMapEntries[k];
                if (e.constantID != consts[i].constant_id || e.size != 4) continue;
                uint32_t value = 0;
                std::memcpy(&value, static_cast<const uint8_t*>(si->pData) + e.offset, 4);
                spvc_constant c = spvc_compiler_get_constant_handle(comp, consts[i].id);
                spvc_constant_set_scalar_u32(c, 0, 0, value);
            }
        }
    }

    // ── Ресурсы ──────────────────────────────────────────────────────
    spvc_resources res = nullptr;
    if (spvc_compiler_create_shader_resources(comp, &res) != SPVC_SUCCESS)
        return fail("reflection");

    const spvc_reflected_resource* list = nullptr;
    size_t count = 0;

    auto remap = [&](spvc_resource_type type, VoglDescClass expect, const char* what,
                     bool allow_ubo_alias = false) -> bool {
        spvc_resources_get_resource_list_for_type(res, type, &list, &count);
        for (size_t i = 0; i < count; ++i) {
            const uint32_t set = spvc_compiler_get_decoration(comp, list[i].id, SpvDecorationDescriptorSet);
            const uint32_t bnd = spvc_compiler_get_decoration(comp, list[i].id, SpvDecorationBinding);
            int32_t base = -1;
            const VoglBindingInfo* b = find_binding(ctx.layout, set, bnd, &base);
            VoglDescClass cls = b ? vogl_desc_class(b->type) : VoglDescClass::None;
            if (b && allow_ubo_alias && expect == VoglDescClass::Ssbo && cls == VoglDescClass::Ubo) {
                // Бывший UBO: слот берём из пространства SSBO (двойник), одинаковый во всех стадиях.
                base = ubo_alias_base(ctx.layout, set, bnd);
                cls = VoglDescClass::Ssbo;
            }
            if (!b || base < 0 || cls != expect) {
                *error = std::string("ресурс (") + what + ") set=" + std::to_string(set) +
                         " binding=" + std::to_string(bnd) + " не найден в pipeline layout или имеет другой тип";
                return false;
            }
            spvc_compiler_set_decoration(comp, list[i].id, SpvDecorationBinding,
                                         static_cast<unsigned>(base));

            if (type == SPVC_RESOURCE_TYPE_UNIFORM_BUFFER ||
                type == SPVC_RESOURCE_TYPE_STORAGE_BUFFER) {
                const char* kind = type == SPVC_RESOURCE_TYPE_UNIFORM_BUFFER
                    ? "ubo" : "ssbo";
                const std::string block_name =
                    std::string("vogl_") + kind + "_" +
                    stage_name(vk_stage) + "_t" +
                    std::to_string(list[i].base_type_id);
                spvc_compiler_set_name(comp, list[i].base_type_id,
                                       block_name.c_str());
            }
        }
        return true;
    };

    bool ok = remap(SPVC_RESOURCE_TYPE_UNIFORM_BUFFER, VoglDescClass::Ubo, "uniform buffer") &&
              remap(SPVC_RESOURCE_TYPE_STORAGE_BUFFER, VoglDescClass::Ssbo, "storage buffer", ctx.ubo_as_ssbo) &&
              remap(SPVC_RESOURCE_TYPE_SAMPLED_IMAGE, VoglDescClass::Texture, "combined image sampler") &&
              remap(SPVC_RESOURCE_TYPE_STORAGE_IMAGE, VoglDescClass::Image, "storage image");
    if (!ok) { spvc_context_destroy(sctx); return false; }

    {   // Сколько storage-блоков использует стадия (массив блоков занимает по слоту на элемент).
        spvc_resources_get_resource_list_for_type(res, SPVC_RESOURCE_TYPE_STORAGE_BUFFER, &list, &count);
        uint32_t blocks = 0;
        for (size_t i = 0; i < count; ++i) {
            spvc_type t = spvc_compiler_get_type_handle(comp, list[i].type_id);
            blocks += spvc_type_get_num_array_dimensions(t) > 0 ? std::max(1u, spvc_type_get_array_dimension(t, 0)) : 1u;
        }
        out->storage_blocks = blocks;
        const GLint limit = stage_ssbo_limit(*ctx.caps, vk_stage);
        if (ctx.ubo_as_ssbo && static_cast<GLint>(blocks) > limit) {
            *error = std::string("UBO→SSBO невозможно: стадия ") + stage_name(vk_stage) + " использует " +
                     std::to_string(blocks) + " storage-блоков, лимит драйвера " + std::to_string(limit);
            spvc_context_destroy(sctx);
            return false;
        }
    }

    // Subpass inputs не поддерживаются.
    spvc_resources_get_resource_list_for_type(res, SPVC_RESOURCE_TYPE_SUBPASS_INPUT, &list, &count);
    if (count > 0) {
        *error = "subpass input attachments не поддерживаются";
        spvc_context_destroy(sctx);
        return false;
    }

    // Раздельные изображения: texel buffers идут напрямую, остальные — через пары.
    spvc_resources_get_resource_list_for_type(res, SPVC_RESOURCE_TYPE_SEPARATE_IMAGE, &list, &count);
    bool has_separate_images = false;
    for (size_t i = 0; i < count; ++i) {
        spvc_type t = spvc_compiler_get_type_handle(comp, list[i].type_id);
        if (spvc_type_get_image_dimension(t) == SpvDimBuffer) {
            const uint32_t set = spvc_compiler_get_decoration(comp, list[i].id, SpvDecorationDescriptorSet);
            const uint32_t bnd = spvc_compiler_get_decoration(comp, list[i].id, SpvDecorationBinding);
            int32_t base = -1;
            const VoglBindingInfo* b = find_binding(ctx.layout, set, bnd, &base);
            if (!b || base < 0) {
                *error = "texel buffer set=" + std::to_string(set) + " binding=" + std::to_string(bnd) + " не найден";
                spvc_context_destroy(sctx);
                return false;
            }
            spvc_compiler_set_decoration(comp, list[i].id, SpvDecorationBinding, static_cast<unsigned>(base));
        } else {
            has_separate_images = true;
        }
    }

    if (has_separate_images) {
        // texelFetch по отдельной текстуре без сэмплера: нужен «пустой» сэмплер.
        spvc_variable_id dummy_smp = 0;
        spvc_compiler_build_dummy_sampler_for_combined_images(comp, &dummy_smp);
        spvc_compiler_build_combined_image_samplers(comp);
        const spvc_combined_image_sampler* combos = nullptr;
        size_t n_combos = 0;
        spvc_compiler_get_combined_image_samplers(comp, &combos, &n_combos);
        for (size_t i = 0; i < n_combos; ++i) {
            const uint32_t is = spvc_compiler_get_decoration(comp, combos[i].image_id, SpvDecorationDescriptorSet);
            const uint32_t ib = spvc_compiler_get_decoration(comp, combos[i].image_id, SpvDecorationBinding);
            uint32_t ss = spvc_compiler_get_decoration(comp, combos[i].sampler_id, SpvDecorationDescriptorSet);
            uint32_t sb = spvc_compiler_get_decoration(comp, combos[i].sampler_id, SpvDecorationBinding);
            const VoglBindingInfo* bi = find_binding(ctx.layout, is, ib);
            const bool is_dummy = dummy_smp != 0 && combos[i].sampler_id == dummy_smp;
            const VoglBindingInfo* bs = is_dummy ? bi : find_binding(ctx.layout, ss, sb);
            if (is_dummy) { ss = UINT32_MAX; sb = 0; }
            if (!bi || !bs) {
                *error = "пара image/sampler: binding отсутствует в pipeline layout";
                spvc_context_destroy(sctx);
                return false;
            }
            // Уже есть такая пара в программе?
            uint32_t unit = UINT32_MAX;
            for (const auto& p : *ctx.pairs)
                if (p.img_set == is && p.img_binding == ib && p.smp_set == ss && p.smp_binding == sb)
                    unit = p.unit;
            if (unit == UINT32_MAX) {
                unit = ctx.layout->next_texture_unit;
                for (const auto& p : *ctx.pairs) unit += p.count;
                VoglTexPair np;
                np.unit = unit;
                np.img_set = is; np.img_binding = ib;
                np.smp_set = ss; np.smp_binding = sb;
                np.count = bi->count;
                np.smp_count = bs->count;
                ctx.pairs->push_back(np);
            }
            spvc_compiler_set_decoration(comp, combos[i].combined_id, SpvDecorationBinding, unit);
            const std::string nm = "vogl_tex" + std::to_string(unit);
            spvc_compiler_set_name(comp, combos[i].combined_id, nm.c_str());
        }
    }

    // Push constants → uniform block в зарезервированном UBO-слоте.
    spvc_resources_get_resource_list_for_type(res, SPVC_RESOURCE_TYPE_PUSH_CONSTANT, &list, &count);
    out->uses_push_constants = count > 0;
    for (size_t i = 0; i < count; ++i) {
        spvc_compiler_set_decoration(comp, list[i].id, SpvDecorationDescriptorSet, 0);
        spvc_compiler_set_decoration(comp, list[i].id, SpvDecorationBinding, ctx.layout->pc_ubo_binding);
        spvc_compiler_set_name(comp, list[i].base_type_id, "VoglPushConstants");
        spvc_compiler_set_name(comp, list[i].id, "vogl_pc");
    }

    const char* source = nullptr;
    if (spvc_compiler_compile(comp, &source) != SPVC_SUCCESS || !source)
        return fail("SPIRV-Cross: компиляция в GLSL");
    out->glsl = source;
    spvc_context_destroy(sctx);

    if (ctx.inject_flip_y && vk_stage == VK_SHADER_STAGE_VERTEX_BIT) {
        // Переименовываем исходный main() и оборачиваем: после него y клип-координаты
        // умножается на vogl_flip_y (+1 / -1, выставляется при применении viewport).
        const std::string needle = "void main()";
        const size_t pos = out->glsl.find(needle);
        if (pos != std::string::npos) {
            out->glsl.replace(pos, needle.size(), "void vogl_entry()");
            out->glsl += "\nuniform float vogl_flip_y = 1.0;\n"
                         "void main()\n{\n    vogl_entry();\n    gl_Position.y *= vogl_flip_y;\n}\n";
        }
    }

    uint32_t h = 2166136261u;
    for (char ch : out->glsl) { h ^= static_cast<uint8_t>(ch); h *= 16777619u; }
    dump_glsl(stage_name(vk_stage), out->glsl, h);
    return true;
}

// ─────────────────────────────────────────────────────────────────────────────
// Компиляция и линковка GL-программы
// ─────────────────────────────────────────────────────────────────────────────

GLuint vogl_link_program(const std::vector<VoglStageSource>& stages, std::string* log) {
    GLuint program = glCreateProgram();
    std::vector<GLuint> shaders;
    bool ok = true;

    for (const auto& s : stages) {
        GLuint sh = glCreateShader(s.gl_stage);
        const char* src = s.glsl.c_str();
        const GLint len = static_cast<GLint>(s.glsl.size());
        glShaderSource(sh, 1, &src, &len);
        glCompileShader(sh);
        GLint status = 0;
        glGetShaderiv(sh, GL_COMPILE_STATUS, &status);
        if (!status) {
            GLint n = 0;
            glGetShaderiv(sh, GL_INFO_LOG_LENGTH, &n);
            std::string info(static_cast<size_t>(std::max(n, 1)), '\0');
            glGetShaderInfoLog(sh, n, nullptr, info.data());
            *log += "Ошибка компиляции GLSL (стадия 0x" + std::to_string(s.gl_stage) + "):\n" + info +
                    "\n--- GLSL ---\n" + s.glsl + "\n";
            ok = false;
        }
        glAttachShader(program, sh);
        shaders.push_back(sh);
    }

    if (ok) {
        glLinkProgram(program);
        GLint status = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &status);
        if (!status) {
            GLint n = 0;
            glGetProgramiv(program, GL_INFO_LOG_LENGTH, &n);
            std::string info(static_cast<size_t>(std::max(n, 1)), '\0');
            glGetProgramInfoLog(program, n, nullptr, info.data());
            *log += "Ошибка линковки программы:\n" + info + "\n";
            ok = false;
        }
    }

    for (GLuint sh : shaders) {
        glDetachShader(program, sh);
        glDeleteShader(sh);
    }
    if (!ok) {
        glDeleteProgram(program);
        return 0;
    }
    return program;
}
