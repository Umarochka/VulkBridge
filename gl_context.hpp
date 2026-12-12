#pragma once
#include "vogl_objects.hpp"

// ─────────────────────────────────────────────────────────────────────────────
// gl_context.hpp — GLX-контекст, потокобезопасный доступ к GL.
//
// GLX-контекст привязывается только к одному потоку одновременно.  Vulkan же
// допускает вызовы из любых потоков.  Поэтому любой код, вызывающий GL,
// создаёт VoglGLScope: он берёт мьютекс устройства, делает контекст current
// в текущем потоке и по выходу отпускает его (восстанавливая контекст,
// который был current до нас — приложение может использовать GL само).
// ─────────────────────────────────────────────────────────────────────────────

// Заполняет физическое устройство по данным OpenGL (требует current context).
void vogl_physical_device_query_gl(VoglPhysicalDevice* phys);

namespace vogl_gl {

// Ловушка X11-ошибок: GLX/X возвращают ошибки асинхронно и по умолчанию
// завершают процесс. На время создания контекстов ставим свой обработчик.
class XErrorTrap {
public:
    explicit XErrorTrap(Display* dpy);
    ~XErrorTrap();
    bool failed();                 // синхронизирует с X-сервером
private:
    Display* dpy_;
    int (*old_)(Display*, XErrorEvent*);
};

// Создать core-контекст 4.6/4.5. Возвращает nullptr при неудаче.
GLXContext create_context(Display* dpy, GLXFBConfig fbc, GLXContext share);

// Подключить GL debug callback при VOGL_GL_DEBUG=1 (контекст должен быть current).
void install_debug_callback();

// Зондирование GL для физического устройства (временный контекст).
bool probe(VoglPhysicalDevice* phys);

// Контекст логического устройства.
VkResult init_device(VoglDevice* dev);
void destroy_device(VoglDevice* dev);

} // namespace vogl_gl

class VoglGLScope {
public:
    explicit VoglGLScope(VoglDevice* dev);
    ~VoglGLScope();
    VoglGLScope(const VoglGLScope&) = delete;
    VoglGLScope& operator=(const VoglGLScope&) = delete;
    bool ok() const { return ok_; }
private:
    VoglDevice* dev_;
    bool ok_ = false;
    bool outermost_ = false;
};

// Принудительно вернуть главный контекст устройства (после presentation).
bool vogl_gl_rebind_main(VoglDevice* dev);

// Проверка GL-ошибок с логированием (под scope).
void vogl_gl_check(const char* where);
