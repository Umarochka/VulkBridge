#pragma once
#include "vogl_objects.hpp"

// ─────────────────────────────────────────────────────────────────────────────
// shader.hpp — SPIR-V → GLSL (SPIRV-Cross) и сборка GL-программ
// ─────────────────────────────────────────────────────────────────────────────

struct VoglStageSource {
    std::string glsl;
    GLenum gl_stage = 0;
    bool uses_push_constants = false;
    uint32_t storage_blocks = 0;      // число storage-блоков стадии (после возможного UBO→SSBO)
};

struct VoglTranslateContext {
    const VoglPipelineLayout* layout = nullptr;
    const VoglGLCaps* caps = nullptr;
    // Накопленные пары «image + sampler» программы (общие для всех стадий).
    std::vector<VoglTexPair>* pairs = nullptr;
    // Вершинный шейдер — последняя стадия перед растеризацией: добавить uniform
    // vogl_flip_y (умножает gl_Position.y) для viewport с отрицательной высотой
    // (VK_KHR_maintenance1 / Vulkan 1.1).
    bool inject_flip_y = false;
    // Все Uniform-блоки переписываются в storage-блоки (spirv_ubo_to_ssbo.hpp); привязки берутся
    // из layout->gl_ubo_alias. Включается pipeline.cpp при ошибке «Buffer block cannot be expressed».
    bool ubo_as_ssbo = false;
};

// Транслирует одну стадию. Возвращает false и заполняет *error при ошибке.
bool vogl_translate_stage(const VkPipelineShaderStageCreateInfo& stage,
                          VoglTranslateContext& ctx,
                          VoglStageSource* out, std::string* error);

// Компилирует и линкует программу. Возвращает 0 при ошибке (лог — в *log).
GLuint vogl_link_program(const std::vector<VoglStageSource>& stages, std::string* log);
