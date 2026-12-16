# Changelog

## 0.2.8 — экспериментальный UBO → SSBO fallback
**Ограничения проверки:** `tests/spirv_rewrite_test.cpp` использует SPIR-V 1.0. Корректность преобразования для SPIR-V 1.4/1.5 и новее не подтверждена. В частности, сочетание `BufferBlock` и storage class `Uniform` нельзя считать допустимым для всех версий SPIR-V. Тест проверяет работу переписчика на тестовом модуле, но не доказывает корректность реальных игровых шейдеров или совместимость с Dota 2.

Добавлен экспериментальный обходной путь для части uniform-блоков, которые SPIRV-Cross не может представить в стандартных layout. Это не универсальное исправление ошибки SPIRV-Cross и не подтверждение совместимости с современными SPIR-V-модулями.
- `spirv_ubo_to_ssbo.hpp` (новый, только std): для переменных класса Uniform меняет декорацию их struct
  `Block` → `BufferBlock` (так SSBO кодируется в SPIR-V ≤ 1.3 и принимается SPIRV-Cross), добавляет переменной
  `NonWritable`; Offset/ArrayStride/MatrixStride/DescriptorSet/Binding сохраняются; push constants не трогаются;
  конфликт «один struct и в Uniform, и в PushConstant» — явная ошибка. Тест: `tests/spirv_rewrite_test.cpp`
  (вручную собранный SPIR-V; CTest `vogl_spirv_rewrite`).
- `pipeline.cpp`: при такой ошибке pipeline транслируется заново в режиме UBO→SSBO **целиком** (все UBO всех стадий),
  поэтому привязка одинакова во всех стадиях. Модули, которым это потребовалось, запоминаются.
  Слоты-«двойники» UBO в пространстве SSBO выделяются в `VoglPipelineLayout::gl_ubo_alias` (после настоящих SSBO).
- `cmd_exec.cpp`: UBO-дескрипторы такого pipeline привязываются через `GL_SHADER_STORAGE_BUFFER` в слот-двойник.
- Проверки реализуемости с явным сообщением: слоты SSBO, лимит storage-блоков стадии
  (`MAX_*_SHADER_STORAGE_BLOCKS`), `MAX_COMBINED_SHADER_STORAGE_BLOCKS`, выравнивание смещений SSBO vs UBO.
- `physical_device.cpp`: читаются лимиты геометрии/тесселяции/compute/combined и печатаются одной строкой
  `Лимиты SSBO: …` при старте (уровень INFO).

## 0.2.6
- shader.cpp: «Cannot find dummy sampler ID» — добавлен dummy-сэмплер для texelFetch по отдельной текстуре (cmd_exec.cpp биндит dummy_sampler).
- pipeline.cpp: кэш неудачных трансляций шейдеров (повторно не транслируются), одинаковые предупреждения печатаются один раз.

## 0.2.5
- Исправлен провал `vb_pnext_create_device` ("VkPhysicalDeviceVulkan12Features field #0"): эталон поддерживаемых фич заполнялся через чтение `sType` по указателю `VkBaseOutStructure*` (нарушение strict aliasing), и при `-O2` GCC 16 терял `samplerMirrorClampToEdge = VK_TRUE`. Заполнение сделано типизированным (`fill_supported<S>`), `sType` читается через `memcpy`.
- В CMake добавлен `-fno-strict-aliasing` для всех целей (как в Mesa).
## 0.2.4
- `vkGetPhysicalDeviceProperties2`: теперь заполняются VkPhysicalDeviceVulkan11/12/13Properties и VkPhysicalDeviceDriverProperties. Раньше они пропускались, и приложение (DXVK, Source 2 и другие движки) читало неинициализированную память. Значения консервативные: subgroupSize = 1, float controls отключены, conformanceVersion = 0, драйвер «VulkBridge».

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
