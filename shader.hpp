#pragma once
#include "vogl_objects.hpp"

// ─────────────────────────────────────────────────────────────────────────────
// shader.hpp — SPIR-V → GLSL (SPIRV-Cross) и сборка GL-программ
// ─────────────────────────────────────────────────────────────────────────────

struct VoglStageSource {
    std::string glsl;
    GLenum gl_stage = 0;
    bool uses_push_constants = false;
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
};

// Транслирует одну стадию. Возвращает false и заполняет *error при ошибке.
bool vogl_translate_stage(const VkPipelineShaderStageCreateInfo& stage,
                          VoglTranslateContext& ctx,
                          VoglStageSource* out, std::string* error);

// Компилирует и линкует программу. Возвращает 0 при ошибке (лог — в *log).
GLuint vogl_link_program(const std::vector<VoglStageSource>& stages, std::string* log);
