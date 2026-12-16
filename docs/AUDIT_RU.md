# VulkBridge — аудит v0.2.0 и разбор проблемы WSI

> **Исторический документ.** Этот аудит относится к ранним версиям v0.2.0–v0.2.2.
> Он не является аудитом v0.2.8. Упомянутые ниже ограничения и предупреждения о
> сборке отражают состояние проекта на момент соответствующих экспериментов.

> Проект называется **VulkBridge**. Префикс `vogl_*`, переменные `VOGL_*` и файл
> `VkICD_opengl.so` сохранены из соображений совместимости с manifest и скриптами.

## 1. Что именно проверено (и чем)

| Утверждение | Основание |
|---|---|
| Сборка v0.2.0 проходит, `vogl_loader_probe` и `vogl_render` — Passed | `diagnostics/v0.2.0_logs/build_v020_fix1.log`, `test_v020_run1.log` (логи пользователя) |
| Экспортированы все 137 команд ядра Vulkan 1.0 | скрипт-сверка `icd_entry.cpp` со списком команд 1.0 (в этом аудите) |
| Явные пробелы в коде совпадают со списком в README | grep по `не поддерж`/`FEATURE_NOT_PRESENT` и т.п. |
| Эталонный mock-ICD **вызывается** loader-ом при loader-owned и ICD-owned surface | `tools/loader_bisect` на loader 1.3.275 (песочница аудита) |

**Не проверено:** эта среда не имеет заголовков Vulkan/GL/SPIRV-Cross и сети, поэтому
**изменения v0.2.1 не компилировались и не запускались на GPU**. Перед ними исходный код v0.2.0
собирался у пользователя. Бегло проверены только баланс скобок, синтаксис `vogl.sh` и изолированная
логика фильтра имён. Первой же сборке могут встретиться ошибки компиляции — пришлите `logs/build.log`.

## 2. Разбор проблемы WSI (supported=0 через loader)

### Факты из логов
1. Через loader: `vkGetPhysicalDeviceSurfaceSupportKHR` → `VK_SUCCESS`, `supported=0`.
2. В сборках с трассировкой строка `SurfaceSupport called` встречается **ровно один раз за запуск** — это
   «прямой» вызов из теста. Вызов через loader **до ICD не доходил**.
3. «Прямой» вызов был некорректным экспериментом: тест передавал ICD **loader-овские** `VkPhysicalDevice`
   (trampoline-объект) и `VkSurfaceKHR` (структура `VkIcdSurface`), да ещё фиктивный `VkInstance=0x1`.
   Его результат (`supported=1`) ничего не доказывает ни за, ни против. В v0.2.1 этот код удалён.
4. Блок `[DIAG] direct` в тесте тоже шёл через loader (`dladdr` показал `libvulkan.so.1`) — это тот же
   путь, что и `normal`, поэтому оба давали 0.
5. **Ни один из присланных логов не получен от текущего `wsi.cpp`** (ICD-owned surface): в них нет
   сообщений `Xlib surface создана` / `SurfaceSupport: family=`. Все они — от старой схемы, где ICD
   не экспортировал `vkCreateXlibSurfaceKHR`. То есть текущая реализация вообще не запускалась.

### Что установлено экспериментом
Mock-ICD (`tools/loader_bisect`, ABI описан вручную) на системном loader 1.3.275:
loader вызывает ICD и при loader-owned surface (в ICD приходит указатель `VkIcdSurfaceXlib`), и при
ICD-owned (loader разворачивает `real_icd_surfaces[i]`). Копирование «причуд» VulkBridge
(`vk_icdGetPhysicalDeviceProcAddr`, `vkEnumerateInstanceVersion`=1.0) поведение не меняет.
Значит, **ownership surface сам по себе не объясняет проблему**, а стандартные ICD-механики работают.

### Что НЕ доказано (честно)
Точная причина на вашем loader 1.4.363 неизвестна. Рабочие гипотезы:
* loader 1.4.x в `terminator_GetPhysicalDeviceSurfaceSupportKHR` возвращает `VK_SUCCESS` с `supported=false`
  без обращения к ICD при определённых условиях (например, если не заполнен dispatch ICD или не включён
  `VK_KHR_surface` для этого ICD) — по описанию из исходников main это именно та форма отказа
  (комментарий «driver doesn't support WSI functionality»), но условие я не смог прочитать целиком
  (GitHub-fetch был ограничен по частоте);
* влияние слоёв (`VK_LAYER_MESA_device_select` присутствует в логах; прогон с `NODEVICE_SELECT` дал тот же
  результат, так что слой маловероятен);
* различие между v0.2.0-кодом, который прогонялся, и текущим кодом.

### Как получить ответ за 3 команды
```bash
./vogl.sh build
./vogl.sh bisect      # mock-ICD: loader виноват или VulkBridge? (нужен только gcc)
./vogl.sh wsi         # vogl_wsi_probe через loader; лог в logs/wsi.log (VK_LOADER_DEBUG=error,warn,driver)
```
Интерпретация:
* `bisect` = «loader НЕ дошёл до ICD» → проблема в loader/слоях/окружении, пришлите `tools/loader_bisect/out/*.log`.
* `bisect` OK, но `wsi` падает и в логе нет `SurfaceSupport:` → дефект в ICD, видимый loader-у; пришлите
  `logs/wsi.log` (теперь в нём сообщения loader-а об ошибках) и `VK_LOADER_DEBUG=all`.
* `wsi` OK → переходите к `./vogl.sh present`.
Дополнительно можно переключить схему владения: `VOGL_WSI_LOADER_SURFACES=1 ./vogl.sh wsi`.

## 3. Изменения v0.2.1
* `icd_entry.cpp`: `vk_icdGetPhysicalDeviceProcAddr` теперь отдаёт **только** функции physical-device уровня
  (раньше — любые, включая `vkCreateInstance`/`vkCreateDevice`-подобные; это нарушало контракт интерфейса v4+);
  удалены безусловные отладочные `fprintf` (в них был ещё и баг `\\n`); переключатель
  `VOGL_WSI_LOADER_SURFACES`.
* `wsi.cpp`: подлинность ICD-owned surface проверяется по реестру инстанса, а не чтением «магии» из
  произвольного указателя (чтение чужой памяти); добавлена поддержка loader-owned `VkIcdSurfaceXlib`
  (раньше обрабатывался только XCB); сообщения об ошибках называют причину.
* Тесты: новый `vogl_wsi_probe` (CTest `vogl_wsi`, код 77 = пропуск без DISPLAY); `vogl_present_test`
  очищен от некорректной диагностики.
* Инструменты: `vogl.sh wsi`, `vogl.sh bisect`, `tools/loader_bisect`.

## 4. Что ещё не сделано (приоритеты)
1. **Подтвердить WSI** через loader на вашей машине (`bisect` → `wsi` → `present`).
2. Запустить `vogl_present_test` и проверить, что треугольник виден **вершиной вверх** (Y-flip при present).
3. Запуск Dota 2 с `VOGL_LOG_LEVEL=2`: собрать из лога список запрошенных, но неподдерживаемых
   расширений/фич. Ядро теперь реализует Vulkan 1.1 + swapchain + maintenance1..3; современные движки могут
   требуют больше (Vulkan 1.1+, дополнительные расширения) — **это предположение, подтвердится логом игры**.
4. Закрыть известные ограничения: subpass inputs, linear tiling, `unnormalizedCoordinates`, depth bounds,
   отрицательная высота viewport (maintenance1), pipeline statistics queries, uint8 индексы.
5. Синхронизация: барьеры сейчас маппятся в `glMemoryBarrier` по маскам; нужен тест на корректность
   compute→graphics и graphics→compute зависимостей.
6. Расширения 1.1-уровня (`vkEnumeratePhysicalDeviceGroups`, `*2` функции без KHR-суффикса, `vkBindBufferMemory2` и др.).


## 5. v0.2.2 — Vulkan 1.1 (что добавлено и чего НЕ хватает)

**Добавлено** (подробности — `CHANGELOG_RU.md`): полный набор функций ядра 1.1, pNext-цепочки в `*2`-запросах,
расширения maintenance1/2/3, dedicated_allocation, bind_memory2, get_memory_requirements2, descriptor_update_template,
get_surface_capabilities2, `vkAcquireNextImage2KHR`, отрицательная высота viewport.
Автоматическая проверка в этом аудите: все 186 зарегистрированных точек входа имеют ровно одно определение.
**Не компилировалось** (см. раздел 1).

**Честные отклонения от спецификации 1.1** (приложения, проверяющие возможности, увидят «нет»):
* subgroup-операции: `supportedOperations = 0` (строго 1.1 требует BASIC в compute) — нужен GL-эквивалент
  (`GL_KHR_shader_subgroup`), которого на Haswell/crocus нет;
* maintenance2: `tessellationDomainOrigin` игнорируется (в GL начало домена иное, чем по умолчанию в Vulkan);
  tessellation/geometry при отрицательной высоте viewport не получают инверсию Y (в лог — предупреждение);
* `vkCmdDispatchBase` с ненулевым `baseGroup` не выполняется (явная ошибка в логе);
* multiview, protected memory, ycbcr, external memory/semaphore/fence, push-descriptor шаблоны — не поддерживаются
  (возвращаются явные отказы, а не «успех»);
* subpass inputs (`INPUT_ATTACHMENT`) по-прежнему не реализованы — вероятно, понадобятся реальным движкам.
