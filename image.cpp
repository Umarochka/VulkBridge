// ─────────────────────────────────────────────────────────────────────────────
// image.cpp — VkImage, VkImageView, VkSampler
//
// VkImage = GL texture с неизменяемым хранилищем (glTextureStorage*), создаётся
// в vkBindImageMemory.  Все 2D-изображения с несколькими слоями (и cube) —
// GL_TEXTURE_2D_ARRAY; cube / 2D / cube-array виды получаются через
// glTextureView (ARB_texture_view).
// VkImageView = GL texture view, либо сам базовый texture, если вид совпадает.
// ─────────────────────────────────────────────────────────────────────────────

#include "gl_context.hpp"
#include "formats.hpp"
#include "gl_enums.hpp"

static GLenum pick_image_target(const VoglImage& im) {
    switch (im.type) {
    case VK_IMAGE_TYPE_1D:
        return im.array_layers == 1 ? GL_TEXTURE_1D : GL_TEXTURE_1D_ARRAY;
    case VK_IMAGE_TYPE_2D:
        if (im.samples > 1)
            return im.array_layers == 1 ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D_MULTISAMPLE_ARRAY;
        if (im.array_layers == 1 && !(im.flags & VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT))
            return GL_TEXTURE_2D;
        return GL_TEXTURE_2D_ARRAY;
    case VK_IMAGE_TYPE_3D:
    default:
        return GL_TEXTURE_3D;
    }
}

VkResult VKAPI_CALL vogl_CreateImage(
    VkDevice device, const VkImageCreateInfo* pInfo,
    const VkAllocationCallbacks*, VkImage* pImage)
{
    vogl_log_call(__func__);
    if (!device || !pInfo || !pImage) return VK_ERROR_INITIALIZATION_FAILED;
    auto* dev = vogl_from<VoglDevice>(device);

    if (pInfo->flags & (VK_IMAGE_CREATE_SPARSE_BINDING_BIT | VK_IMAGE_CREATE_SPARSE_RESIDENCY_BIT |
                        VK_IMAGE_CREATE_SPARSE_ALIASED_BIT))
        return VK_ERROR_FEATURE_NOT_PRESENT;
    if (pInfo->tiling != VK_IMAGE_TILING_OPTIMAL) {
        vogl_log_warn("CreateImage: tiling LINEAR не поддерживается");
        return VK_ERROR_FORMAT_NOT_SUPPORTED;
    }
    const VoglFormatInfo* fi = vogl_format_info(pInfo->format);
    if (!fi || !vogl_format_available(dev->physical, fi)) {
        vogl_log_warn("CreateImage: формат %d не поддерживается", static_cast<int>(pInfo->format));
        return VK_ERROR_FORMAT_NOT_SUPPORTED;
    }

    auto* im = new (std::nothrow) VoglImage();
    if (!im) return VK_ERROR_OUT_OF_HOST_MEMORY;
    im->dev = dev;
    im->flags = pInfo->flags;
    im->type = pInfo->imageType;
    im->format = pInfo->format;
    im->extent = pInfo->extent;
    im->mip_levels = pInfo->mipLevels ? pInfo->mipLevels : 1;
    im->array_layers = pInfo->arrayLayers ? pInfo->arrayLayers : 1;
    im->samples = static_cast<uint32_t>(pInfo->samples);
    im->usage = pInfo->usage;
    im->tiling = pInfo->tiling;
    im->fi = fi;
    im->target = pick_image_target(*im);
    *pImage = vogl_to<VkImage>(im);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_DestroyImage(VkDevice device, VkImage image, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    if (!device || !image) return;
    auto* im = vogl_from<VoglImage>(image);
    if (im->tex && im->owns_tex) {
        VoglGLScope scope(vogl_from<VoglDevice>(device));
        if (scope.ok()) glDeleteTextures(1, &im->tex);
    }
    delete im;
}

void VKAPI_CALL vogl_GetImageMemoryRequirements(VkDevice, VkImage image, VkMemoryRequirements* p) {
    vogl_log_call(__func__);
    if (!image || !p) return;
    auto* im = vogl_from<VoglImage>(image);
    p->size = vogl_image_size_estimate(im->fi, im->type, im->extent, im->mip_levels,
                                       im->array_layers, im->samples);
    p->alignment = 4096;
    p->memoryTypeBits = 0x9;    // типы 0 и 3 (DEVICE_LOCAL)
}

VkResult VKAPI_CALL vogl_BindImageMemory(
    VkDevice device, VkImage image, VkDeviceMemory memory, VkDeviceSize offset)
{
    vogl_log_call(__func__);
    if (!device || !image || !memory) return VK_ERROR_INITIALIZATION_FAILED;
    auto* dev = vogl_from<VoglDevice>(device);
    auto* im = vogl_from<VoglImage>(image);
    auto* mem = vogl_from<VoglMemory>(memory);
    if (im->tex) return VK_ERROR_INITIALIZATION_FAILED;

    VoglGLScope scope(dev);
    if (!scope.ok()) return VK_ERROR_DEVICE_LOST;

    vogl_gl_check("BindImageMemory (до)");
    GLuint tex = 0;
    glCreateTextures(im->target, 1, &tex);
    const GLenum fmt = im->fi->internal;
    const GLsizei w = static_cast<GLsizei>(im->extent.width);
    const GLsizei h = static_cast<GLsizei>(im->extent.height);
    const GLsizei d = static_cast<GLsizei>(im->extent.depth);
    const GLsizei levels = static_cast<GLsizei>(im->mip_levels);
    const GLsizei layers = static_cast<GLsizei>(im->array_layers);
    const GLsizei samples = static_cast<GLsizei>(im->samples);

    switch (im->target) {
    case GL_TEXTURE_1D:              glTextureStorage1D(tex, levels, fmt, w); break;
    case GL_TEXTURE_1D_ARRAY:        glTextureStorage2D(tex, levels, fmt, w, layers); break;
    case GL_TEXTURE_2D:              glTextureStorage2D(tex, levels, fmt, w, h); break;
    case GL_TEXTURE_2D_ARRAY:        glTextureStorage3D(tex, levels, fmt, w, h, layers); break;
    case GL_TEXTURE_3D:              glTextureStorage3D(tex, levels, fmt, w, h, d); break;
    case GL_TEXTURE_2D_MULTISAMPLE:  glTextureStorage2DMultisample(tex, samples, fmt, w, h, GL_TRUE); break;
    case GL_TEXTURE_2D_MULTISAMPLE_ARRAY:
        glTextureStorage3DMultisample(tex, samples, fmt, w, h, layers, GL_TRUE); break;
    default: break;
    }
    const GLenum err = glGetError();
    if (err != GL_NO_ERROR) {
        vogl_log_warn("glTextureStorage не удался: 0x%x (формат %d, %dx%d, layers %d, mips %d, samples %d)",
                      err, static_cast<int>(im->format), w, h, layers, levels, samples);
        glDeleteTextures(1, &tex);
        return err == GL_OUT_OF_MEMORY ? VK_ERROR_OUT_OF_DEVICE_MEMORY : VK_ERROR_INITIALIZATION_FAILED;
    }
    im->tex = tex;
    im->owns_tex = true;
    im->mem = mem;
    im->offset = offset;
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_GetImageSubresourceLayout(
    VkDevice, VkImage, const VkImageSubresource*, VkSubresourceLayout* p)
{
    vogl_log_call(__func__);
    if (p) *p = {};
}

void VKAPI_CALL vogl_GetImageSparseMemoryRequirements(
    VkDevice, VkImage, uint32_t* pCount, VkSparseImageMemoryRequirements*)
{
    vogl_log_call(__func__);
    if (pCount) *pCount = 0;
}

// ─────────────────────────────────────────────────────────────────────────────
// Image view
// ─────────────────────────────────────────────────────────────────────────────

VkResult VKAPI_CALL vogl_CreateImageView(
    VkDevice device, const VkImageViewCreateInfo* pInfo,
    const VkAllocationCallbacks*, VkImageView* pView)
{
    vogl_log_call(__func__);
    if (!device || !pInfo || !pView) return VK_ERROR_INITIALIZATION_FAILED;
    auto* dev = vogl_from<VoglDevice>(device);
    auto* img = vogl_from<VoglImage>(pInfo->image);
    if (!img->tex) {
        vogl_log_warn("CreateImageView: изображение не привязано к памяти");
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    const VoglFormatInfo* fi = vogl_format_info(pInfo->format);
    if (!fi) return VK_ERROR_FORMAT_NOT_SUPPORTED;

    const bool ms = img->samples > 1;
    GLenum target = GL_TEXTURE_2D;
    switch (pInfo->viewType) {
    case VK_IMAGE_VIEW_TYPE_1D:         target = GL_TEXTURE_1D; break;
    case VK_IMAGE_VIEW_TYPE_1D_ARRAY:   target = GL_TEXTURE_1D_ARRAY; break;
    case VK_IMAGE_VIEW_TYPE_2D:         target = ms ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D; break;
    case VK_IMAGE_VIEW_TYPE_2D_ARRAY:   target = ms ? GL_TEXTURE_2D_MULTISAMPLE_ARRAY : GL_TEXTURE_2D_ARRAY; break;
    case VK_IMAGE_VIEW_TYPE_CUBE:       target = GL_TEXTURE_CUBE_MAP; break;
    case VK_IMAGE_VIEW_TYPE_CUBE_ARRAY: target = GL_TEXTURE_CUBE_MAP_ARRAY; break;
    case VK_IMAGE_VIEW_TYPE_3D:         target = GL_TEXTURE_3D; break;
    default: return VK_ERROR_INITIALIZATION_FAILED;
    }

    VkImageSubresourceRange r = pInfo->subresourceRange;
    if (r.levelCount == VK_REMAINING_MIP_LEVELS) r.levelCount = img->mip_levels - r.baseMipLevel;
    if (r.layerCount == VK_REMAINING_ARRAY_LAYERS) r.layerCount = img->array_layers - r.baseArrayLayer;

    GLuint num_layers = r.layerCount;
    GLuint min_layer = r.baseArrayLayer;
    if (target == GL_TEXTURE_3D) { num_layers = 1; min_layer = 0; }
    else if (target == GL_TEXTURE_1D || target == GL_TEXTURE_2D || target == GL_TEXTURE_2D_MULTISAMPLE)
        num_layers = 1;
    else if (target == GL_TEXTURE_CUBE_MAP) num_layers = 6;

    const GLenum sw[4] = {
        vogl_gl_swizzle(pInfo->components.r, GL_RED),
        vogl_gl_swizzle(pInfo->components.g, GL_GREEN),
        vogl_gl_swizzle(pInfo->components.b, GL_BLUE),
        vogl_gl_swizzle(pInfo->components.a, GL_ALPHA)};
    const bool identity_swizzle = sw[0] == GL_RED && sw[1] == GL_GREEN && sw[2] == GL_BLUE && sw[3] == GL_ALPHA;
    const bool stencil_only = r.aspectMask == VK_IMAGE_ASPECT_STENCIL_BIT && (fi->flags & FMT_DEPTH);

    const bool same_as_base =
        target == img->target && fi->internal == img->fi->internal &&
        r.baseMipLevel == 0 && r.levelCount == img->mip_levels &&
        min_layer == 0 && (num_layers == img->array_layers || target == GL_TEXTURE_3D ||
                           target == GL_TEXTURE_2D || target == GL_TEXTURE_1D ||
                           target == GL_TEXTURE_2D_MULTISAMPLE) &&
        identity_swizzle && !stencil_only;

    auto* view = new (std::nothrow) VoglImageView();
    if (!view) return VK_ERROR_OUT_OF_HOST_MEMORY;
    view->image = img;
    view->view_type = pInfo->viewType;
    view->format = pInfo->format;
    view->fi = fi;
    view->range = r;
    view->swizzle = pInfo->components;
    view->internal = fi->internal;
    view->level_count = r.levelCount;
    view->layer_count = num_layers;
    view->attach_level = 0;

    if (same_as_base) {
        view->tex = img->tex;
        view->target = img->target;
        view->owns_tex = false;
    } else {
        VoglGLScope scope(dev);
        if (!scope.ok()) { delete view; return VK_ERROR_DEVICE_LOST; }
        vogl_gl_check("CreateImageView (до)");
        GLuint vt = 0;
        glGenTextures(1, &vt);
        glTextureView(vt, target, img->tex, fi->internal, r.baseMipLevel, r.levelCount, min_layer, num_layers);
        const GLenum err = glGetError();
        if (err != GL_NO_ERROR) {
            vogl_log_warn("glTextureView не удался: 0x%x (формат %d -> %d, target 0x%x)",
                          err, static_cast<int>(img->format), static_cast<int>(pInfo->format), target);
            glDeleteTextures(1, &vt);
            delete view;
            return VK_ERROR_INITIALIZATION_FAILED;
        }
        if (!identity_swizzle) {
            const GLint swz[4] = {static_cast<GLint>(sw[0]), static_cast<GLint>(sw[1]),
                                  static_cast<GLint>(sw[2]), static_cast<GLint>(sw[3])};
            glTextureParameteriv(vt, GL_TEXTURE_SWIZZLE_RGBA, swz);
        }
        if (fi->flags & FMT_DEPTH && fi->flags & FMT_STENCIL)
            glTextureParameteri(vt, GL_DEPTH_STENCIL_TEXTURE_MODE, stencil_only ? GL_STENCIL_INDEX : GL_DEPTH_COMPONENT);
        view->tex = vt;
        view->target = target;
        view->owns_tex = true;
    }
    *pView = vogl_to<VkImageView>(view);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_DestroyImageView(VkDevice device, VkImageView view, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    if (!device || !view) return;
    auto* v = vogl_from<VoglImageView>(view);
    if (v->owns_tex && v->tex) {
        VoglGLScope scope(vogl_from<VoglDevice>(device));
        if (scope.ok()) glDeleteTextures(1, &v->tex);
    }
    delete v;
}

// ─────────────────────────────────────────────────────────────────────────────
// Sampler
// ─────────────────────────────────────────────────────────────────────────────

VkResult VKAPI_CALL vogl_CreateSampler(
    VkDevice device, const VkSamplerCreateInfo* pInfo,
    const VkAllocationCallbacks*, VkSampler* pSampler)
{
    vogl_log_call(__func__);
    if (!device || !pInfo || !pSampler) return VK_ERROR_INITIALIZATION_FAILED;
    auto* dev = vogl_from<VoglDevice>(device);
    if (pInfo->unnormalizedCoordinates) {
        vogl_log_warn("CreateSampler: unnormalizedCoordinates не поддерживается");
        return VK_ERROR_FEATURE_NOT_PRESENT;
    }
    auto* s = new (std::nothrow) VoglSampler();
    if (!s) return VK_ERROR_OUT_OF_HOST_MEMORY;
    s->ci = *pInfo;
    s->ci.pNext = nullptr;

    VoglGLScope scope(dev);
    if (!scope.ok()) { delete s; return VK_ERROR_DEVICE_LOST; }
    glCreateSamplers(1, &s->id);
    const GLuint id = s->id;

    const bool min_near = pInfo->minFilter == VK_FILTER_NEAREST;
    const bool mip_near = pInfo->mipmapMode == VK_SAMPLER_MIPMAP_MODE_NEAREST;
    GLenum min_filter;
    if (min_near) min_filter = mip_near ? GL_NEAREST_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_LINEAR;
    else          min_filter = mip_near ? GL_LINEAR_MIPMAP_NEAREST  : GL_LINEAR_MIPMAP_LINEAR;
    glSamplerParameteri(id, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(min_filter));
    glSamplerParameteri(id, GL_TEXTURE_MAG_FILTER, pInfo->magFilter == VK_FILTER_NEAREST ? GL_NEAREST : GL_LINEAR);
    glSamplerParameteri(id, GL_TEXTURE_WRAP_S, static_cast<GLint>(vogl_gl_address_mode(pInfo->addressModeU)));
    glSamplerParameteri(id, GL_TEXTURE_WRAP_T, static_cast<GLint>(vogl_gl_address_mode(pInfo->addressModeV)));
    glSamplerParameteri(id, GL_TEXTURE_WRAP_R, static_cast<GLint>(vogl_gl_address_mode(pInfo->addressModeW)));
    glSamplerParameterf(id, GL_TEXTURE_LOD_BIAS, pInfo->mipLodBias);
    glSamplerParameterf(id, GL_TEXTURE_MIN_LOD, pInfo->minLod);
    glSamplerParameterf(id, GL_TEXTURE_MAX_LOD, pInfo->maxLod);
    if (dev->physical->caps.anisotropy) {
        const float a = pInfo->anisotropyEnable
            ? std::min(pInfo->maxAnisotropy, dev->physical->caps.max_anisotropy) : 1.0f;
        glSamplerParameterf(id, GL_TEXTURE_MAX_ANISOTROPY_EXT, std::max(a, 1.0f));
    }
    if (pInfo->compareEnable) {
        glSamplerParameteri(id, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glSamplerParameteri(id, GL_TEXTURE_COMPARE_FUNC, static_cast<GLint>(vogl_gl_compare_op(pInfo->compareOp)));
    } else {
        glSamplerParameteri(id, GL_TEXTURE_COMPARE_MODE, GL_NONE);
    }

    switch (pInfo->borderColor) {
    case VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK:
    case VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK:
    case VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE: {
        float c[4] = {0, 0, 0, 0};
        if (pInfo->borderColor == VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK) c[3] = 1.0f;
        if (pInfo->borderColor == VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE) c[0] = c[1] = c[2] = c[3] = 1.0f;
        glSamplerParameterfv(id, GL_TEXTURE_BORDER_COLOR, c);
        break;
    }
    default: {
        GLint c[4] = {0, 0, 0, 0};
        if (pInfo->borderColor == VK_BORDER_COLOR_INT_OPAQUE_BLACK) c[3] = 1;
        if (pInfo->borderColor == VK_BORDER_COLOR_INT_OPAQUE_WHITE) c[0] = c[1] = c[2] = c[3] = 1;
        glSamplerParameterIiv(id, GL_TEXTURE_BORDER_COLOR, c);
        break;
    }
    }
    vogl_gl_check("CreateSampler");
    *pSampler = vogl_to<VkSampler>(s);
    return VK_SUCCESS;
}

void VKAPI_CALL vogl_DestroySampler(VkDevice device, VkSampler sampler, const VkAllocationCallbacks*) {
    vogl_log_call(__func__);
    if (!device || !sampler) return;
    auto* s = vogl_from<VoglSampler>(sampler);
    if (s->id) {
        VoglGLScope scope(vogl_from<VoglDevice>(device));
        if (scope.ok()) glDeleteSamplers(1, &s->id);
    }
    delete s;
}
