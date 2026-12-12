# VOGL v0.2.0 — Vulkan → OpenGL (Vulkan ICD для Intel HD 4600 / Mesa Crocus)

Vulkan ICD, который транслирует Vulkan 1.0 в OpenGL 4.5/4.6. Цель — запускать
нативные Vulkan-приложения (в перспективе Dota 2) на GPU, где собственный
Vulkan-драйвер неполноценен, а OpenGL работает аппаратно.

> **Статус: ранняя экспериментальная версия. Создан ламером при промощи разных ИИ с ручными тестами и доработками** Он написан
> без доступа к заголовкам Vulkan/OpenGL. Первая сборка почти наверняка выдаст
> ошибки компиляции — пришлите `logs/build.log`, исправим. Совместимость с Dota 2
> **не заявляется** и не проверена.

## Что изменилось по сравнению с v0.1.2

v0.1.x хранила память как `malloc` и перезаливала её в GL при каждом submit — это
затирало результаты GPU и не позволяло рендерить. v0.2.0 — переписанное ядро:

| Область | Реализация |
|---|---|
| Память | `VkDeviceMemory` = GL buffer (`glNamedBufferStorage`); host-visible — persistent+coherent mapping, `vkMapMemory` отдаёт реальный указатель. DEVICE_LOCAL-буфер создаётся лениво |
| Буферы | диапазон внутри GL-буфера памяти (`glBindBufferRange`, `glCopyNamedBufferSubData`) |
| Изображения | GL texture (`glTextureStorage*`), виды — `glTextureView`, MSAA, массивы, cube, 3D, BC1–BC7 |
| Шейдеры | SPIR-V → GLSL 450 через SPIRV-Cross, переразметка set/binding в плоские GL-слоты, раздельные image+sampler → combined sampler, push constants → UBO, specialization constants |
| Pipeline | программа GL + VAO + «фиксированное состояние» (blend, depth/stencil, raster, MSAA, динамическое состояние) |
| Команды | запись в `std::variant`, воспроизведение в `vkQueueSubmit` одним проходом под GL-контекстом |
| Render pass | FBO на framebuffer, clear/load ops, subpass draw buffers, resolve |
| Синхронизация | fence = `glFenceSync`; семафоры — порядок GL; барьеры → `glMemoryBarrier` |
| WSI | surface создаёт loader (Xlib/XCB); swapchain на GL-текстурах; present = blit с переворотом Y в окно через shared GLX-контекст + `glXSwapBuffers` |
| Потоки | любой вызов GL идёт под `VoglGLScope` (мьютекс + привязка контекста к текущему потоку) |

### Важные семантические решения

* **Y не переворачивается.** Строка 0 текстуры = NDC y = −1 и в Vulkan, и в GL, поэтому данные
  текстур совпадают. Глубина [0,1] — `glClipControl(LOWER_LEFT, ZERO_TO_ONE)`.
* **Порядок обхода инвертирован** (`VK_FRONT_FACE_COUNTER_CLOCKWISE` → `GL_CW`), потому что Vulkan и GL
  определяют «против часовой» в зеркальных системах координат. Проверяется тестом A.
* Presentation переворачивает картинку по Y при blit в окно.

## Сборка и проверка (Arch Linux)

```bash
./vogl.sh setup      # проверит пакеты (в т.ч. glslang для тестов), спросит перед установкой
./vogl.sh build      # лог: logs/build.log
./vogl.sh test       # ctest: loader probe + render
./vogl.sh render     # offscreen-тесты: треугольник, текстура+UBO, compute
./vogl.sh present    # окно X11 на 3 секунды (должен быть виден треугольник ВЕРШИНОЙ ВВЕРХ)
./vogl.sh vulkaninfo # vulkaninfo --summary через изолированный ICD
./vogl.sh report     # диагностический отчёт
```

Системные ICD не заменяются: используется `VK_DRIVER_FILES=build/icd_test/vogl_icd.json`.

### Переменные окружения

| Переменная | Действие |
|---|---|
| `VOGL_LOG_LEVEL=0..3` | уровень логов (3 = debug) |
| `VOGL_LOG_CALLS=1` | лог каждого вызова Vulkan |
| `VOGL_GL_DEBUG=1` | GL debug output (сообщения драйвера в лог) |
| `VOGL_DUMP_SHADERS=/tmp/vogl_shaders` | сохранять сгенерированный GLSL |
| `VOGL_GL_STICKY=1` | не отпускать GL-контекст между вызовами (быстрее, только для однопоточных приложений) |

## Запуск игры (после прохождения тестов)

Steam → Dota 2 → Параметры запуска:

```
VK_DRIVER_FILES=/путь/к/VOGL_v0.2.0/build/icd_test/vogl_icd.json VOGL_LOG_LEVEL=2 %command% -vulkan
```

Лог покажет, какие **расширения/фичи Vulkan игра запросила и мы не поддерживаем** —
это главный источник сведений о том, что дописывать дальше (ищите строки
`Instance extension не поддерживается`, `Device extension не поддерживается`,
`Запрошена неподдерживаемая feature`).

## Поддерживаемое

Vulkan 1.0; instance: `VK_KHR_surface`, `VK_KHR_xlib_surface`, `VK_KHR_xcb_surface`,
`VK_KHR_get_physical_device_properties2`; device: `VK_KHR_swapchain`.
Графика и compute, draw/indexed/indirect, динамическое состояние, push constants,
UBO/SSBO/storage image/texel buffers, дескрипторы (в т.ч. dynamic), queries (occlusion,
timestamp), события, secondary command buffers, blit/copy/resolve/clear.

## Известные ограничения

* subpass input attachments (шейдер с `subpassInput` отклоняется при создании pipeline);
* linear tiling, sparse resources, `unnormalizedCoordinates`;
* depth bounds, wide lines, pipeline statistics queries, отрицательная высота viewport (maintenance1);
* `gl_ViewportIndex/gl_Layer` из вершинных шейдеров, индексы `uint8`;
* буфер команд `vkCmdDrawIndexedIndirect` с index buffer со смещением работает только если буфер команд host-visible;
* depth-only/stencil-only копии буфер↔изображение для комбинированных D24S8/D32S8;
* Vulkan 1.1+ и расширения, которые может требовать актуальная Dota 2, **не реализованы**.

## Структура

`icd_entry.cpp` (экспорт loader) · `instance.cpp`, `physical_device.cpp`, `device.cpp` · `gl_context.*` (GLX, потоки) ·
`formats.*` (VkFormat→GL) · `memory_buffer.cpp`, `image.cpp` · `shader.*` (SPIRV-Cross) · `pipeline.cpp`
(layout/descriptors/pipelines/render pass) · `cmd_record.cpp` (vkCmd*) · `cmd_exec.cpp` (GL replay) · `sync.cpp` · `wsi.cpp` ·
`tests/`.
