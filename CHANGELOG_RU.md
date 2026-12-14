# Changelog

## 0.2.2 (VulkBridge) — экспериментальная реализация Vulkan 1.1

Версия ICD заявляет API Vulkan 1.1. Реализована значительная часть интерфейса
и функций ядра 1.1, однако это **не означает полной реализации спецификации
или прохождения Vulkan Conformance Tests**.

Известны ограничения и неподдерживаемые возможности; см. `docs/AUDIT_RU.md`.
Совместимость с произвольными Vulkan-приложениями не подтверждена.

* API версии **1.1** (инстанс и устройство; manifest `api_version` 1.1.0).
* `vulkan11.cpp`: все функции ядра 1.1 — `*2`-запросы с обработкой pNext-цепочек
  (subgroup/point clipping/maintenance3/ID/multiview/protected; фичи multiview, 16-bit storage,
  variable pointers, protected memory, ycbcr, draw parameters — честно `false`), `vkBindBuffer/ImageMemory2`,
  `vkGet*MemoryRequirements2` (+`VkMemoryDedicatedRequirements`), `vkTrimCommandPool`, `vkGetDeviceQueue2`,
  `vkGetDescriptorSetLayoutSupport`, `vkEnumeratePhysicalDeviceGroups`, external-*-properties (нет внешних
  типов), descriptor update templates, `vkAcquireNextImage2KHR`, `VK_KHR_get_surface_capabilities2`.
* Расширения устройства: maintenance1/2/3, dedicated_allocation, get_memory_requirements2, bind_memory2,
  descriptor_update_template, sampler_mirror_clamp_to_edge, storage_buffer_storage_class,
  relaxed_block_layout, device_group; инстанса: get_surface_capabilities2, device_group_creation.
* **Viewport с отрицательной высотой** (maintenance1, обязателен для 1.1): область пересчитывается,
  Y инвертируется в вершинном шейдере через uniform `vogl_flip_y` (только если VS — последняя стадия).
* `CreateDevice` понимает фичи ядра 1.1 в pNext и отклоняет неподдерживаемые.

## 0.2.1 (VulkBridge)
WSI: реестр ICD-owned поверхностей, поддержка loader-owned Xlib, корректный `vk_icdGetPhysicalDeviceProcAddr`,
диагностика; тест `vogl_wsi_probe` (через loader); команды `vogl.sh wsi` / `vogl.sh bisect`; `tools/loader_bisect`;
аудит в `docs/AUDIT_RU.md`. **Не компилировалось** в среде автора правок.

## 0.2.0
Полная переработка ядра (см. README_RU.md): память на persistent GL-буферах, изображения/виды/семплеры,
SPIR-V→GLSL, pipelines, воспроизведение команд, render pass/FBO, fence/events/queries, WSI (Xlib/XCB, swapchain,
presentation через GLX), многопоточный доступ к GL. Новые тесты: `vogl_render_test`, `vogl_present_test`.
Удалены прежние модули и тест `vogl_probe` v0.1 (проверял, что image-барьеры отклоняются).
Код не компилировался автором — ожидаются ошибки первой сборки.

## 0.1.2
Loader/ICD, instance/device, CPU-память с перезаливкой в GL, vkCmdCopyBuffer/UpdateBuffer/FillBuffer,
pipeline barrier (буферные), fence/semaphore/event.
