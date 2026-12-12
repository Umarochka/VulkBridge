# Changelog

## 0.2.0
Полная переработка ядра (см. README_RU.md): память на persistent GL-буферах, изображения/виды/семплеры,
SPIR-V→GLSL, pipelines, воспроизведение команд, render pass/FBO, fence/events/queries, WSI (Xlib/XCB, swapchain,
presentation через GLX), многопоточный доступ к GL. Новые тесты: `vogl_render_test`, `vogl_present_test`.
Удалены прежние модули и тест `vogl_probe` v0.1 (проверял, что image-барьеры отклоняются).
Код не компилировался автором — ожидаются ошибки первой сборки.

## 0.1.2
Loader/ICD, instance/device, CPU-память с перезаливкой в GL, vkCmdCopyBuffer/UpdateBuffer/FillBuffer,
pipeline barrier (буферные), fence/semaphore/event.
