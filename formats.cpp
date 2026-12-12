// ─────────────────────────────────────────────────────────────────────────────
// formats.cpp — VkFormat ↔ OpenGL: форматы текстур, вершинные форматы,
//               возможности форматов (VkFormatProperties).
// ─────────────────────────────────────────────────────────────────────────────

#include "formats.hpp"

namespace {

constexpr uint32_t R = FMT_RENDER;
constexpr uint32_t S = FMT_STORAGE;
constexpr uint32_t I = FMT_INT;
constexpr uint32_t T = FMT_TEXBUF;
constexpr uint32_t G = FMT_SRGB;
constexpr uint32_t N = FMT_SIGNED;
constexpr uint32_t BGRA = FMT_BGRA;

#define FM(vk, internal, fmt, type, bytes, flags) \
    { vk, internal, fmt, type, 1, 1, bytes, flags }
#define FC(vk, internal, bytes, flags) \
    { vk, internal, 0, 0, 4, 4, bytes, (flags) | FMT_COMPRESSED }

const VoglFormatInfo kFormats[] = {
    // ── 8 бит ───────────────────────────────────────────────────────────
    FM(VK_FORMAT_R8_UNORM,  GL_R8,       GL_RED, GL_UNSIGNED_BYTE, 1, R|S|T),
    FM(VK_FORMAT_R8_SNORM,  GL_R8_SNORM, GL_RED, GL_BYTE,          1, S|T|N),
    FM(VK_FORMAT_R8_UINT,   GL_R8UI,     GL_RED_INTEGER, GL_UNSIGNED_BYTE, 1, R|S|I|T),
    FM(VK_FORMAT_R8_SINT,   GL_R8I,      GL_RED_INTEGER, GL_BYTE,  1, R|S|I|T|N),
    FM(VK_FORMAT_R8G8_UNORM, GL_RG8,       GL_RG, GL_UNSIGNED_BYTE, 2, R|S|T),
    FM(VK_FORMAT_R8G8_SNORM, GL_RG8_SNORM, GL_RG, GL_BYTE,          2, S|T|N),
    FM(VK_FORMAT_R8G8_UINT,  GL_RG8UI,     GL_RG_INTEGER, GL_UNSIGNED_BYTE, 2, R|S|I|T),
    FM(VK_FORMAT_R8G8_SINT,  GL_RG8I,      GL_RG_INTEGER, GL_BYTE,  2, R|S|I|T|N),
    FM(VK_FORMAT_R8G8B8A8_UNORM, GL_RGBA8,       GL_RGBA, GL_UNSIGNED_BYTE, 4, R|S|T),
    FM(VK_FORMAT_R8G8B8A8_SNORM, GL_RGBA8_SNORM, GL_RGBA, GL_BYTE,          4, S|T|N),
    FM(VK_FORMAT_R8G8B8A8_UINT,  GL_RGBA8UI,     GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, 4, R|S|I|T),
    FM(VK_FORMAT_R8G8B8A8_SINT,  GL_RGBA8I,      GL_RGBA_INTEGER, GL_BYTE, 4, R|S|I|T|N),
    FM(VK_FORMAT_R8G8B8A8_SRGB,  GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, 4, R|G),
    FM(VK_FORMAT_A8B8G8R8_UNORM_PACK32, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4, R|S|T),
    FM(VK_FORMAT_A8B8G8R8_SRGB_PACK32,  GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, 4, R|G),
    FM(VK_FORMAT_B8G8R8A8_UNORM, GL_RGBA8,        GL_BGRA, GL_UNSIGNED_BYTE, 4, R|BGRA),
    FM(VK_FORMAT_B8G8R8A8_SRGB,  GL_SRGB8_ALPHA8, GL_BGRA, GL_UNSIGNED_BYTE, 4, R|G|BGRA),

    // ── 16 бит ──────────────────────────────────────────────────────────
    FM(VK_FORMAT_R16_UNORM,  GL_R16,       GL_RED, GL_UNSIGNED_SHORT, 2, R|S|T),
    FM(VK_FORMAT_R16_SNORM,  GL_R16_SNORM, GL_RED, GL_SHORT,          2, S|T|N),
    FM(VK_FORMAT_R16_UINT,   GL_R16UI,     GL_RED_INTEGER, GL_UNSIGNED_SHORT, 2, R|S|I|T),
    FM(VK_FORMAT_R16_SINT,   GL_R16I,      GL_RED_INTEGER, GL_SHORT,  2, R|S|I|T|N),
    FM(VK_FORMAT_R16_SFLOAT, GL_R16F,      GL_RED, GL_HALF_FLOAT,     2, R|S|T|N),
    FM(VK_FORMAT_R16G16_UNORM,  GL_RG16,       GL_RG, GL_UNSIGNED_SHORT, 4, R|S|T),
    FM(VK_FORMAT_R16G16_SNORM,  GL_RG16_SNORM, GL_RG, GL_SHORT,          4, S|T|N),
    FM(VK_FORMAT_R16G16_UINT,   GL_RG16UI,     GL_RG_INTEGER, GL_UNSIGNED_SHORT, 4, R|S|I|T),
    FM(VK_FORMAT_R16G16_SINT,   GL_RG16I,      GL_RG_INTEGER, GL_SHORT,  4, R|S|I|T|N),
    FM(VK_FORMAT_R16G16_SFLOAT, GL_RG16F,      GL_RG, GL_HALF_FLOAT,     4, R|S|T|N),
    FM(VK_FORMAT_R16G16B16A16_UNORM,  GL_RGBA16,       GL_RGBA, GL_UNSIGNED_SHORT, 8, R|S|T),
    FM(VK_FORMAT_R16G16B16A16_SNORM,  GL_RGBA16_SNORM, GL_RGBA, GL_SHORT,          8, S|T|N),
    FM(VK_FORMAT_R16G16B16A16_UINT,   GL_RGBA16UI,     GL_RGBA_INTEGER, GL_UNSIGNED_SHORT, 8, R|S|I|T),
    FM(VK_FORMAT_R16G16B16A16_SINT,   GL_RGBA16I,      GL_RGBA_INTEGER, GL_SHORT,  8, R|S|I|T|N),
    FM(VK_FORMAT_R16G16B16A16_SFLOAT, GL_RGBA16F,      GL_RGBA, GL_HALF_FLOAT,     8, R|S|T|N),

    // ── 32 бита ─────────────────────────────────────────────────────────
    FM(VK_FORMAT_R32_UINT,   GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, 4, R|S|I|T),
    FM(VK_FORMAT_R32_SINT,   GL_R32I,  GL_RED_INTEGER, GL_INT,          4, R|S|I|T|N),
    FM(VK_FORMAT_R32_SFLOAT, GL_R32F,  GL_RED,         GL_FLOAT,        4, R|S|T|N),
    FM(VK_FORMAT_R32G32_UINT,   GL_RG32UI, GL_RG_INTEGER, GL_UNSIGNED_INT, 8, R|S|I|T),
    FM(VK_FORMAT_R32G32_SINT,   GL_RG32I,  GL_RG_INTEGER, GL_INT,          8, R|S|I|T|N),
    FM(VK_FORMAT_R32G32_SFLOAT, GL_RG32F,  GL_RG,         GL_FLOAT,        8, R|S|T|N),
    FM(VK_FORMAT_R32G32B32_UINT,   GL_RGB32UI, GL_RGB_INTEGER, GL_UNSIGNED_INT, 12, I|T),
    FM(VK_FORMAT_R32G32B32_SINT,   GL_RGB32I,  GL_RGB_INTEGER, GL_INT,          12, I|T|N),
    FM(VK_FORMAT_R32G32B32_SFLOAT, GL_RGB32F,  GL_RGB,         GL_FLOAT,        12, T|N),
    FM(VK_FORMAT_R32G32B32A32_UINT,   GL_RGBA32UI, GL_RGBA_INTEGER, GL_UNSIGNED_INT, 16, R|S|I|T),
    FM(VK_FORMAT_R32G32B32A32_SINT,   GL_RGBA32I,  GL_RGBA_INTEGER, GL_INT,          16, R|S|I|T|N),
    FM(VK_FORMAT_R32G32B32A32_SFLOAT, GL_RGBA32F,  GL_RGBA,         GL_FLOAT,        16, R|S|T|N),

    // ── Упакованные ─────────────────────────────────────────────────────
    FM(VK_FORMAT_A2B10G10R10_UNORM_PACK32, GL_RGB10_A2,   GL_RGBA,
       GL_UNSIGNED_INT_2_10_10_10_REV, 4, R|S|T),
    FM(VK_FORMAT_A2B10G10R10_UINT_PACK32,  GL_RGB10_A2UI, GL_RGBA_INTEGER,
       GL_UNSIGNED_INT_2_10_10_10_REV, 4, R|S|I),
    FM(VK_FORMAT_A2R10G10B10_UNORM_PACK32, GL_RGB10_A2,   GL_BGRA,
       GL_UNSIGNED_INT_2_10_10_10_REV, 4, R|BGRA),
    FM(VK_FORMAT_B10G11R11_UFLOAT_PACK32,  GL_R11F_G11F_B10F, GL_RGB,
       GL_UNSIGNED_INT_10F_11F_11F_REV, 4, R|S),
    FM(VK_FORMAT_E5B9G9R9_UFLOAT_PACK32,   GL_RGB9_E5, GL_RGB,
       GL_UNSIGNED_INT_5_9_9_9_REV, 4, 0),
    FM(VK_FORMAT_R5G6B5_UNORM_PACK16, GL_RGB565, GL_RGB, GL_UNSIGNED_SHORT_5_6_5,     2, R),
    FM(VK_FORMAT_B5G6R5_UNORM_PACK16, GL_RGB565, GL_RGB, GL_UNSIGNED_SHORT_5_6_5_REV, 2, R),
    FM(VK_FORMAT_R4G4B4A4_UNORM_PACK16, GL_RGBA4, GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4, 2, R),
    FM(VK_FORMAT_B4G4R4A4_UNORM_PACK16, GL_RGBA4, GL_BGRA, GL_UNSIGNED_SHORT_4_4_4_4, 2, R|BGRA),
    FM(VK_FORMAT_R5G5B5A1_UNORM_PACK16, GL_RGB5_A1, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1, 2, R),
    FM(VK_FORMAT_A1R5G5B5_UNORM_PACK16, GL_RGB5_A1, GL_BGRA, GL_UNSIGNED_SHORT_1_5_5_5_REV, 2, R|BGRA),

    // ── Глубина / трафарет ──────────────────────────────────────────────
    FM(VK_FORMAT_D16_UNORM,           GL_DEPTH_COMPONENT16,  GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT, 2, FMT_DEPTH),
    FM(VK_FORMAT_X8_D24_UNORM_PACK32, GL_DEPTH_COMPONENT24,  GL_DEPTH_COMPONENT, GL_UNSIGNED_INT,   4, FMT_DEPTH),
    FM(VK_FORMAT_D32_SFLOAT,          GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT,          4, FMT_DEPTH),
    FM(VK_FORMAT_S8_UINT,             GL_STENCIL_INDEX8,     GL_STENCIL_INDEX,   GL_UNSIGNED_BYTE,  1, FMT_STENCIL|I),
    FM(VK_FORMAT_D24_UNORM_S8_UINT,   GL_DEPTH24_STENCIL8,   GL_DEPTH_STENCIL,   GL_UNSIGNED_INT_24_8, 4, FMT_DEPTH|FMT_STENCIL),
    FM(VK_FORMAT_D32_SFLOAT_S8_UINT,  GL_DEPTH32F_STENCIL8,  GL_DEPTH_STENCIL,
       GL_FLOAT_32_UNSIGNED_INT_24_8_REV, 8, FMT_DEPTH|FMT_STENCIL),

    // ── BC ──────────────────────────────────────────────────────────────
    FC(VK_FORMAT_BC1_RGB_UNORM_BLOCK,   GL_COMPRESSED_RGB_S3TC_DXT1_EXT,        8,  FMT_NEED_S3TC),
    FC(VK_FORMAT_BC1_RGB_SRGB_BLOCK,    GL_COMPRESSED_SRGB_S3TC_DXT1_EXT,       8,  FMT_NEED_S3TC|G),
    FC(VK_FORMAT_BC1_RGBA_UNORM_BLOCK,  GL_COMPRESSED_RGBA_S3TC_DXT1_EXT,       8,  FMT_NEED_S3TC),
    FC(VK_FORMAT_BC1_RGBA_SRGB_BLOCK,   GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT, 8,  FMT_NEED_S3TC|G),
    FC(VK_FORMAT_BC2_UNORM_BLOCK,       GL_COMPRESSED_RGBA_S3TC_DXT3_EXT,       16, FMT_NEED_S3TC),
    FC(VK_FORMAT_BC2_SRGB_BLOCK,        GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT, 16, FMT_NEED_S3TC|G),
    FC(VK_FORMAT_BC3_UNORM_BLOCK,       GL_COMPRESSED_RGBA_S3TC_DXT5_EXT,       16, FMT_NEED_S3TC),
    FC(VK_FORMAT_BC3_SRGB_BLOCK,        GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT, 16, FMT_NEED_S3TC|G),
    FC(VK_FORMAT_BC4_UNORM_BLOCK,       GL_COMPRESSED_RED_RGTC1,                8,  FMT_NEED_RGTC),
    FC(VK_FORMAT_BC4_SNORM_BLOCK,       GL_COMPRESSED_SIGNED_RED_RGTC1,         8,  FMT_NEED_RGTC|N),
    FC(VK_FORMAT_BC5_UNORM_BLOCK,       GL_COMPRESSED_RG_RGTC2,                 16, FMT_NEED_RGTC),
    FC(VK_FORMAT_BC5_SNORM_BLOCK,       GL_COMPRESSED_SIGNED_RG_RGTC2,          16, FMT_NEED_RGTC|N),
    FC(VK_FORMAT_BC6H_UFLOAT_BLOCK,     GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT,  16, FMT_NEED_BPTC),
    FC(VK_FORMAT_BC6H_SFLOAT_BLOCK,     GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT,    16, FMT_NEED_BPTC|N),
    FC(VK_FORMAT_BC7_UNORM_BLOCK,       GL_COMPRESSED_RGBA_BPTC_UNORM,          16, FMT_NEED_BPTC),
    FC(VK_FORMAT_BC7_SRGB_BLOCK,        GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM,    16, FMT_NEED_BPTC|G),
};

#undef FM
#undef FC

const std::unordered_map<int, const VoglFormatInfo*>& format_map() {
    static const std::unordered_map<int, const VoglFormatInfo*> map = [] {
        std::unordered_map<int, const VoglFormatInfo*> m;
        for (const auto& f : kFormats) m[static_cast<int>(f.vk)] = &f;
        return m;
    }();
    return map;
}

} // namespace

const VoglFormatInfo* vogl_format_info(VkFormat format) {
    const auto& m = format_map();
    auto it = m.find(static_cast<int>(format));
    return it == m.end() ? nullptr : it->second;
}

bool vogl_format_available(const VoglPhysicalDevice* phys, const VoglFormatInfo* fi) {
    if (!fi) return false;
    if (fi->flags & FMT_NEED_S3TC) return phys->caps.s3tc;
    if (fi->flags & FMT_NEED_RGTC) return phys->caps.rgtc;
    if (fi->flags & FMT_NEED_BPTC) return phys->caps.bptc;
    return true;
}

VkImageAspectFlags vogl_format_aspects(VkFormat format) {
    const VoglFormatInfo* fi = vogl_format_info(format);
    if (!fi) return VK_IMAGE_ASPECT_COLOR_BIT;
    VkImageAspectFlags a = 0;
    if (fi->flags & FMT_DEPTH)   a |= VK_IMAGE_ASPECT_DEPTH_BIT;
    if (fi->flags & FMT_STENCIL) a |= VK_IMAGE_ASPECT_STENCIL_BIT;
    return a ? a : VK_IMAGE_ASPECT_COLOR_BIT;
}

uint32_t vogl_format_texel_bytes(const VoglFormatInfo* fi) {
    return fi ? fi->block_bytes : 4;
}

VkFormatProperties vogl_format_properties(const VoglPhysicalDevice* phys, VkFormat format) {
    VkFormatProperties p{};
    const VoglFormatInfo* fi = vogl_format_info(format);

    // Вершинные буферы: независимо от текстурной таблицы.
    if (vogl_vertex_format(format).valid)
        p.bufferFeatures |= VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT;

    if (!fi || !vogl_format_available(phys, fi)) return p;

    VkFormatFeatureFlags opt = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                               VK_FORMAT_FEATURE_TRANSFER_SRC_BIT |
                               VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    const bool is_int = (fi->flags & FMT_INT) != 0;
    const bool is_ds = (fi->flags & (FMT_DEPTH | FMT_STENCIL)) != 0;

    if (!is_int) opt |= VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    if (!(fi->flags & FMT_COMPRESSED)) opt |= VK_FORMAT_FEATURE_BLIT_SRC_BIT;

    if (fi->flags & FMT_RENDER) {
        opt |= VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
        if (!is_int) opt |= VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT;
    }
    if (is_ds) {
        opt |= VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
        if (fi->flags & FMT_STENCIL && !(fi->flags & FMT_DEPTH))
            opt &= ~VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    }
    if (fi->flags & FMT_STORAGE) {
        opt |= VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT;
        if (fi->vk == VK_FORMAT_R32_UINT || fi->vk == VK_FORMAT_R32_SINT)
            opt |= VK_FORMAT_FEATURE_STORAGE_IMAGE_ATOMIC_BIT;
    }
    p.optimalTilingFeatures = opt;

    if (fi->flags & FMT_TEXBUF) {
        p.bufferFeatures |= VK_FORMAT_FEATURE_UNIFORM_TEXEL_BUFFER_BIT;
        if (fi->flags & FMT_STORAGE) {
            p.bufferFeatures |= VK_FORMAT_FEATURE_STORAGE_TEXEL_BUFFER_BIT;
            if (fi->vk == VK_FORMAT_R32_UINT || fi->vk == VK_FORMAT_R32_SINT)
                p.bufferFeatures |= VK_FORMAT_FEATURE_STORAGE_TEXEL_BUFFER_ATOMIC_BIT;
        }
    }
    // linearTilingFeatures = 0: линейные изображения не поддерживаются.
    return p;
}

VkDeviceSize vogl_image_size_estimate(const VoglFormatInfo* fi, VkImageType type,
                                      VkExtent3D extent, uint32_t mips,
                                      uint32_t layers, uint32_t samples)
{
    if (!fi) return 4096;
    uint64_t total = 0;
    for (uint32_t l = 0; l < mips; ++l) {
        uint64_t w = vogl_mip_dim(extent.width, l);
        uint64_t h = (type == VK_IMAGE_TYPE_1D) ? 1 : vogl_mip_dim(extent.height, l);
        uint64_t d = (type == VK_IMAGE_TYPE_3D) ? vogl_mip_dim(extent.depth, l) : 1;
        uint64_t bx = (w + fi->block_w - 1) / fi->block_w;
        uint64_t by = (h + fi->block_h - 1) / fi->block_h;
        total += bx * by * d * fi->block_bytes;
    }
    total *= static_cast<uint64_t>(layers) * (samples ? samples : 1);
    return vogl_align_up(total ? total : 1, 4096);
}

// ─────────────────────────────────────────────────────────────────────────────
// Вершинные форматы
// ─────────────────────────────────────────────────────────────────────────────

VoglVertexFormat vogl_vertex_format(VkFormat f) {
    VoglVertexFormat v;
    v.valid = true;
    auto set = [&](GLint size, GLenum type, bool norm, bool integer) {
        v.size = size; v.type = type;
        v.normalized = norm ? GL_TRUE : GL_FALSE; v.integer = integer;
    };

#define V8(base, n) \
    case VK_FORMAT_##base##_UNORM:   set(n, GL_UNSIGNED_BYTE, true,  false); return v; \
    case VK_FORMAT_##base##_SNORM:   set(n, GL_BYTE,          true,  false); return v; \
    case VK_FORMAT_##base##_USCALED: set(n, GL_UNSIGNED_BYTE, false, false); return v; \
    case VK_FORMAT_##base##_SSCALED: set(n, GL_BYTE,          false, false); return v; \
    case VK_FORMAT_##base##_UINT:    set(n, GL_UNSIGNED_BYTE, false, true);  return v; \
    case VK_FORMAT_##base##_SINT:    set(n, GL_BYTE,          false, true);  return v;
#define V16(base, n) \
    case VK_FORMAT_##base##_UNORM:   set(n, GL_UNSIGNED_SHORT, true,  false); return v; \
    case VK_FORMAT_##base##_SNORM:   set(n, GL_SHORT,          true,  false); return v; \
    case VK_FORMAT_##base##_USCALED: set(n, GL_UNSIGNED_SHORT, false, false); return v; \
    case VK_FORMAT_##base##_SSCALED: set(n, GL_SHORT,          false, false); return v; \
    case VK_FORMAT_##base##_UINT:    set(n, GL_UNSIGNED_SHORT, false, true);  return v; \
    case VK_FORMAT_##base##_SINT:    set(n, GL_SHORT,          false, true);  return v; \
    case VK_FORMAT_##base##_SFLOAT:  set(n, GL_HALF_FLOAT,     false, false); return v;
#define V32(base, n) \
    case VK_FORMAT_##base##_UINT:    set(n, GL_UNSIGNED_INT, false, true);  return v; \
    case VK_FORMAT_##base##_SINT:    set(n, GL_INT,          false, true);  return v; \
    case VK_FORMAT_##base##_SFLOAT:  set(n, GL_FLOAT,        false, false); return v;

    switch (f) {
    V8(R8, 1) V8(R8G8, 2) V8(R8G8B8, 3) V8(R8G8B8A8, 4)
    V16(R16, 1) V16(R16G16, 2) V16(R16G16B16, 3) V16(R16G16B16A16, 4)
    V32(R32, 1) V32(R32G32, 2) V32(R32G32B32, 3) V32(R32G32B32A32, 4)
    case VK_FORMAT_B8G8R8A8_UNORM:
        set(GL_BGRA, GL_UNSIGNED_BYTE, true, false); return v;
    case VK_FORMAT_A8B8G8R8_UNORM_PACK32:
        set(4, GL_UNSIGNED_BYTE, true, false); return v;
    case VK_FORMAT_A8B8G8R8_SNORM_PACK32:
        set(4, GL_BYTE, true, false); return v;
    case VK_FORMAT_A8B8G8R8_UINT_PACK32:
        set(4, GL_UNSIGNED_BYTE, false, true); return v;
    case VK_FORMAT_A8B8G8R8_SINT_PACK32:
        set(4, GL_BYTE, false, true); return v;
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
        set(4, GL_UNSIGNED_INT_2_10_10_10_REV, true, false); return v;
    case VK_FORMAT_A2B10G10R10_SNORM_PACK32:
        set(4, GL_INT_2_10_10_10_REV, true, false); return v;
    case VK_FORMAT_A2B10G10R10_USCALED_PACK32:
        set(4, GL_UNSIGNED_INT_2_10_10_10_REV, false, false); return v;
    case VK_FORMAT_A2B10G10R10_SSCALED_PACK32:
        set(4, GL_INT_2_10_10_10_REV, false, false); return v;
    case VK_FORMAT_A2R10G10B10_UNORM_PACK32:
        set(GL_BGRA, GL_UNSIGNED_INT_2_10_10_10_REV, true, false); return v;
    case VK_FORMAT_A2R10G10B10_SNORM_PACK32:
        set(GL_BGRA, GL_INT_2_10_10_10_REV, true, false); return v;
    case VK_FORMAT_B10G11R11_UFLOAT_PACK32:
        set(3, GL_UNSIGNED_INT_10F_11F_11F_REV, false, false); return v;
    default:
        break;
    }
#undef V8
#undef V16
#undef V32
    v.valid = false;
    return v;
}
