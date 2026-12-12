// ─────────────────────────────────────────────────────────────────────────────
// gl_context.cpp — GLX-контекст VOGL
// ─────────────────────────────────────────────────────────────────────────────

#include "gl_context.hpp"

namespace vogl_gl {

// ─────────────────────────────────────────────────────────────────────────────
// XErrorTrap
// ─────────────────────────────────────────────────────────────────────────────

static std::atomic<int> g_x_error{0};

static int vogl_x_error_handler(Display*, XErrorEvent* e) {
    g_x_error.store(static_cast<int>(e->error_code));
    return 0;
}

XErrorTrap::XErrorTrap(Display* dpy) : dpy_(dpy), old_(nullptr) {
    XSync(dpy_, False);
    g_x_error.store(0);
    old_ = XSetErrorHandler(vogl_x_error_handler);
}

XErrorTrap::~XErrorTrap() {
    XSync(dpy_, False);
    XSetErrorHandler(old_);
}

bool XErrorTrap::failed() {
    XSync(dpy_, False);
    return g_x_error.load() != 0;
}

// ─────────────────────────────────────────────────────────────────────────────
// Создание контекста
// ─────────────────────────────────────────────────────────────────────────────

typedef GLXContext (*PFNCreateContextAttribs)(Display*, GLXFBConfig, GLXContext, int, const int*);

GLXContext create_context(Display* dpy, GLXFBConfig fbc, GLXContext share) {
    auto create = reinterpret_cast<PFNCreateContextAttribs>(
        glXGetProcAddressARB(reinterpret_cast<const GLubyte*>("glXCreateContextAttribsARB")));
    if (!create) {
        vogl_log_warn("glXCreateContextAttribsARB недоступен");
        return nullptr;
    }

    const bool debug = std::getenv("VOGL_GL_DEBUG") != nullptr;
    const int versions[][2] = {{4, 6}, {4, 5}};
    for (const auto& ver : versions) {
        int attrs[] = {
            GLX_CONTEXT_MAJOR_VERSION_ARB, ver[0],
            GLX_CONTEXT_MINOR_VERSION_ARB, ver[1],
            GLX_CONTEXT_PROFILE_MASK_ARB, GLX_CONTEXT_CORE_PROFILE_BIT_ARB,
            GLX_CONTEXT_FLAGS_ARB, debug ? GLX_CONTEXT_DEBUG_BIT_ARB : 0,
            0
        };
        XErrorTrap trap(dpy);
        GLXContext ctx = create(dpy, fbc, share, True, attrs);
        if (ctx && !trap.failed()) {
            vogl_log_info("Создан OpenGL %d.%d core context", ver[0], ver[1]);
            return ctx;
        }
        if (ctx) glXDestroyContext(dpy, ctx);
    }
    return nullptr;
}

static void APIENTRY gl_debug_cb(GLenum source, GLenum type, GLuint id,
                                 GLenum severity, GLsizei length,
                                 const GLchar* message, const void*)
{
    (void)source; (void)length;
    if (severity == GL_DEBUG_SEVERITY_NOTIFICATION) return;
    vogl_log_warn("[GL debug] type=0x%x id=%u severity=0x%x: %s", type, id, severity, message);
}

void install_debug_callback() {
    if (!std::getenv("VOGL_GL_DEBUG")) return;
    glEnable(GL_DEBUG_OUTPUT);
    glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
    glDebugMessageCallback(gl_debug_cb, nullptr);
}

static GLXFBConfig choose_offscreen_fbconfig(Display* dpy) {
    const int attrs[] = {
        GLX_X_RENDERABLE, True,
        GLX_DRAWABLE_TYPE, GLX_PBUFFER_BIT,
        GLX_RENDER_TYPE, GLX_RGBA_BIT,
        GLX_RED_SIZE, 8, GLX_GREEN_SIZE, 8, GLX_BLUE_SIZE, 8, GLX_ALPHA_SIZE, 8,
        GLX_DEPTH_SIZE, 0, GLX_STENCIL_SIZE, 0,
        GLX_DOUBLEBUFFER, False,
        0
    };
    int count = 0;
    GLXFBConfig* configs = glXChooseFBConfig(dpy, DefaultScreen(dpy), attrs, &count);
    if (!configs || count == 0) {
        if (configs) XFree(configs);
        return nullptr;
    }
    GLXFBConfig fbc = configs[0];
    XFree(configs);
    return fbc;
}

// ─────────────────────────────────────────────────────────────────────────────
// Зондирование
// ─────────────────────────────────────────────────────────────────────────────

bool probe(VoglPhysicalDevice* phys) {
    Display* dpy = phys->instance->dpy;
    GLXFBConfig fbc = choose_offscreen_fbconfig(dpy);
    if (!fbc) {
        vogl_log_warn("glXChooseFBConfig: нет конфигурации с pbuffer");
        return false;
    }
    const int pb_attrs[] = {GLX_PBUFFER_WIDTH, 16, GLX_PBUFFER_HEIGHT, 16, 0};
    GLXPbuffer pbuf = 0;
    {
        XErrorTrap trap(dpy);
        pbuf = glXCreatePbuffer(dpy, fbc, pb_attrs);
        if (trap.failed()) pbuf = 0;
    }
    if (!pbuf) { vogl_log_warn("glXCreatePbuffer не удался"); return false; }

    GLXContext ctx = create_context(dpy, fbc, nullptr);
    if (!ctx) {
        glXDestroyPbuffer(dpy, pbuf);
        vogl_log_warn("Не удалось создать OpenGL 4.5+ core context");
        return false;
    }

    // Сохраняем контекст приложения.
    GLXContext   prev_ctx  = glXGetCurrentContext();
    GLXDrawable  prev_draw = glXGetCurrentDrawable();
    GLXDrawable  prev_read = glXGetCurrentReadDrawable();
    Display*     prev_dpy  = glXGetCurrentDisplay();

    bool ok = false;
    if (glXMakeContextCurrent(dpy, pbuf, pbuf, ctx)) {
        vogl_physical_device_query_gl(phys);
        ok = phys->probed;
        glXMakeContextCurrent(dpy, 0, 0, nullptr);
    }
    if (prev_ctx && prev_dpy)
        glXMakeContextCurrent(prev_dpy, prev_draw, prev_read, prev_ctx);

    glXDestroyContext(dpy, ctx);
    glXDestroyPbuffer(dpy, pbuf);
    return ok;
}

// ─────────────────────────────────────────────────────────────────────────────
// Контекст логического устройства
// ─────────────────────────────────────────────────────────────────────────────

VkResult init_device(VoglDevice* dev) {
    Display* dpy = dev->physical->instance->dpy;
    dev->fb_config = choose_offscreen_fbconfig(dpy);
    if (!dev->fb_config) return VK_ERROR_INITIALIZATION_FAILED;

    const int pb_attrs[] = {GLX_PBUFFER_WIDTH, 16, GLX_PBUFFER_HEIGHT, 16, 0};
    {
        XErrorTrap trap(dpy);
        dev->pbuf = glXCreatePbuffer(dpy, dev->fb_config, pb_attrs);
        if (trap.failed()) dev->pbuf = 0;
    }
    if (!dev->pbuf) return VK_ERROR_INITIALIZATION_FAILED;

    dev->ctx = create_context(dpy, dev->fb_config, nullptr);
    if (!dev->ctx) {
        glXDestroyPbuffer(dpy, dev->pbuf);
        dev->pbuf = 0;
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    const char* sticky = std::getenv("VOGL_GL_STICKY");
    dev->gl_sticky = sticky && sticky[0] == '1';

    VoglGLScope scope(dev);
    if (!scope.ok()) return VK_ERROR_INITIALIZATION_FAILED;

    install_debug_callback();

    // Глобальное состояние, нужное для семантики Vulkan.
    glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);   // глубина [0,1]
    glProvokingVertex(GL_FIRST_VERTEX_CONVENTION);
    glEnable(GL_FRAMEBUFFER_SRGB);                  // sRGB-вложения кодируются всегда
    glEnable(GL_SCISSOR_TEST);                      // в Vulkan scissor всегда активен
    glEnable(GL_MULTISAMPLE);
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
    glEnable(GL_PROGRAM_POINT_SIZE);
    glPointParameteri(GL_POINT_SPRITE_COORD_ORIGIN, GL_UPPER_LEFT);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);

    glCreateFramebuffers(1, &dev->scratch_fbo_a);
    glCreateFramebuffers(1, &dev->scratch_fbo_b);
    glCreateVertexArrays(1, &dev->dummy_vao);

    dev->push_ring_size = 4u << 20;
    glCreateBuffers(1, &dev->push_ring);
    glNamedBufferStorage(dev->push_ring, static_cast<GLsizeiptr>(dev->push_ring_size),
                         nullptr, GL_DYNAMIC_STORAGE_BIT);

    // Заглушки для незаполненных дескрипторов.
    glCreateTextures(GL_TEXTURE_2D, 1, &dev->dummy_tex_2d);
    glTextureStorage2D(dev->dummy_tex_2d, 1, GL_RGBA8, 1, 1);
    const uint32_t zero = 0;
    glTextureSubImage2D(dev->dummy_tex_2d, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &zero);
    glCreateSamplers(1, &dev->dummy_sampler);

    vogl_gl_check("init_device");
    vogl_log_info("GL backend: %s | %s | %s",
                  dev->physical->gl_version.c_str(),
                  dev->physical->gl_renderer.c_str(),
                  dev->physical->gl_vendor.c_str());
    return VK_SUCCESS;
}

void destroy_device(VoglDevice* dev) {
    if (!dev->physical || !dev->physical->instance) return;
    Display* dpy = dev->physical->instance->dpy;
    if (dev->ctx) {
        {
            VoglGLScope scope(dev);
            if (scope.ok()) {
                if (dev->scratch_fbo_a) glDeleteFramebuffers(1, &dev->scratch_fbo_a);
                if (dev->scratch_fbo_b) glDeleteFramebuffers(1, &dev->scratch_fbo_b);
                if (dev->dummy_vao) glDeleteVertexArrays(1, &dev->dummy_vao);
                if (dev->push_ring) glDeleteBuffers(1, &dev->push_ring);
                if (dev->dummy_tex_2d) glDeleteTextures(1, &dev->dummy_tex_2d);
                if (dev->dummy_sampler) glDeleteSamplers(1, &dev->dummy_sampler);
            }
        }
        if (glXGetCurrentContext() == dev->ctx) glXMakeContextCurrent(dpy, 0, 0, nullptr);
        glXDestroyContext(dpy, dev->ctx);
        dev->ctx = nullptr;
    }
    if (dev->pbuf) {
        glXDestroyPbuffer(dpy, dev->pbuf);
        dev->pbuf = 0;
    }
}

} // namespace vogl_gl

// ─────────────────────────────────────────────────────────────────────────────
// VoglGLScope
// ─────────────────────────────────────────────────────────────────────────────

VoglGLScope::VoglGLScope(VoglDevice* dev) : dev_(dev) {
    if (!dev_ || !dev_->ctx) return;
    dev_->gl_waiters.fetch_add(1);
    dev_->gl_mutex.lock();
    dev_->gl_waiters.fetch_sub(1);

    if (dev_->gl_depth++ == 0) {
        outermost_ = true;
        Display* dpy = dev_->physical->instance->dpy;
        dev_->prev_ctx  = glXGetCurrentContext();
        dev_->prev_draw = glXGetCurrentDrawable();
        dev_->prev_read = glXGetCurrentReadDrawable();
        dev_->prev_dpy  = glXGetCurrentDisplay();
        if (dev_->prev_ctx == dev_->ctx) {
            ok_ = true;
        } else {
            ok_ = glXMakeContextCurrent(dpy, dev_->pbuf, dev_->pbuf, dev_->ctx) != 0;
            if (!ok_) vogl_log_warn("glXMakeContextCurrent (device) failed");
        }
    } else {
        ok_ = true;
    }
}

VoglGLScope::~VoglGLScope() {
    if (!dev_ || !dev_->ctx) return;
    if (--dev_->gl_depth == 0 && outermost_) {
        Display* dpy = dev_->physical->instance->dpy;
        const bool keep = dev_->gl_sticky && dev_->gl_waiters.load() == 0 &&
                          dev_->prev_ctx == nullptr;
        if (!keep) {
            if (dev_->prev_ctx && dev_->prev_ctx != dev_->ctx && dev_->prev_dpy) {
                glXMakeContextCurrent(dev_->prev_dpy, dev_->prev_draw,
                                      dev_->prev_read, dev_->prev_ctx);
            } else if (glXGetCurrentContext() != nullptr) {
                glXMakeContextCurrent(dpy, 0, 0, nullptr);
            }
        }
    }
    dev_->gl_mutex.unlock();
}

bool vogl_gl_rebind_main(VoglDevice* dev) {
    Display* dpy = dev->physical->instance->dpy;
    if (glXGetCurrentContext() == dev->ctx) return true;
    return glXMakeContextCurrent(dpy, dev->pbuf, dev->pbuf, dev->ctx) != 0;
}

void vogl_gl_check(const char* where) {
    GLenum err;
    int n = 0;
    while ((err = glGetError()) != GL_NO_ERROR && n++ < 8)
        vogl_log_warn("GL error 0x%04x в %s", static_cast<unsigned>(err), where);
}
