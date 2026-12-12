#pragma once
#include "vogl_objects.hpp"

// ─────────────────────────────────────────────────────────────────────────────
// formats.hpp — таблица VkFormat → OpenGL и вычисление возможностей форматов
// ─────────────────────────────────────────────────────────────────────────────

enum VoglFmtFlags : uint32_t {
    FMT_COMPRESSED = 1u << 0,
    FMT_DEPTH      = 1u << 1,
    FMT_STENCIL    = 1u << 2,
    FMT_INT        = 1u << 3,   // UINT/SINT (integer sampler)
    FMT_SRGB       = 1u << 4,
    FMT_RENDER     = 1u << 5,   // цветовое вложение
    FMT_STORAGE    = 1u << 6,   // image load/store
    FMT_NOFILTER   = 1u << 7,   // линейная фильтрация недоступна
    FMT_TEXBUF     = 1u << 8,   // допустим как texel buffer
    FMT_NEED_S3TC  = 1u << 9,
    FMT_NEED_RGTC  = 1u << 10,
    FMT_NEED_BPTC  = 1u << 11,
    FMT_BGRA       = 1u << 12,  // порядок каналов BGRA в памяти Vulkan
    FMT_SIGNED     = 1u << 13,
};

struct VoglFormatInfo {
    VkFormat vk;
    GLenum internal;     // sized internal format (или compressed)
    GLenum format;       // формат загрузки (0 для compressed)
    GLenum type;         // тип загрузки (0 для compressed)
    uint8_t block_w, block_h, block_bytes;
    uint32_t flags;
};

const VoglFormatInfo* vogl_format_info(VkFormat format);
bool vogl_format_available(const VoglPhysicalDevice* phys, const VoglFormatInfo* fi);
VkImageAspectFlags vogl_format_aspects(VkFormat format);
VkFormatProperties vogl_format_properties(const VoglPhysicalDevice* phys, VkFormat format);

struct VoglVertexFormat {
    bool valid = false;
    GLint size = 4;            // число компонент или GL_BGRA
    GLenum type = GL_FLOAT;
    GLboolean normalized = GL_FALSE;
    bool integer = false;      // использовать glVertexAttribIFormat
};
VoglVertexFormat vogl_vertex_format(VkFormat format);

// Оценка размера GL-хранилища для изображения (для vkGetImageMemoryRequirements).
VkDeviceSize vogl_image_size_estimate(const VoglFormatInfo* fi, VkImageType type,
                                      VkExtent3D extent, uint32_t mips,
                                      uint32_t layers, uint32_t samples);

// Размер одной «строки блоков» / слоя при передаче буфер<->изображение.
uint32_t vogl_format_texel_bytes(const VoglFormatInfo* fi);
