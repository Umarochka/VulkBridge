# VulkBridge — Vulkan-to-OpenGL ICD

**An experimental Vulkan-to-OpenGL translation layer for Linux.**

[English](#english) | [Русский](#русский)

**Repository:** https://github.com/Umarochka/VulkBridge
**License:** [PolyForm Noncommercial 1.0.0](https://polyformproject.org/licenses/noncommercial/1.0.0)
**Status:** Experimental / Early Development

---

# English

## Overview

VulkBridge is an experimental Vulkan Installable Client Driver (ICD) that aims to translate Vulkan API operations into OpenGL commands.

The project was originally called VOGL, but it turned out that Valve already had something with the exact same name. To avoid future confusion, the project was renamed; however, "VOGL" still appears throughout the codebase, as changing every instance of "VOGL" to "VulkBridge" would be a difficult task.

The project's long-term goal is to make it possible to run Vulkan applications on Linux systems where native Vulkan support is unavailable or incomplete, by using an existing OpenGL implementation as the rendering backend.

VulkBridge is currently a research and development project. It is not a complete Vulkan implementation and should not be expected to run arbitrary Vulkan applications or games.

## Project Goals

- Implement a Vulkan ICD compatible with the Vulkan loader.
- Translate Vulkan operations into OpenGL commands.
- Use OpenGL as the graphics backend.
- Support resource management and command execution.
- Implement synchronization and presentation.
- Explore the possibility of running Vulkan applications on hardware with limited Vulkan support.

## Architecture

The intended translation path is:

```text
Vulkan Application
        |
        v
   Vulkan Loader
        |
        v
    VulkBridge ICD
        |
        v
 Vulkan-to-OpenGL
    Translation
        |
        v
   OpenGL / GLX
        |
        v
     GPU Driver
        |
        v
      GPU
```

VulkBridge acts as an intermediate layer between Vulkan applications and the system's OpenGL implementation.

## Development Status

VulkBridge is under active development. The following capabilities have been implemented or investigated to varying degrees:

- Vulkan loader integration and ICD interface negotiation.
- Vulkan instance and physical-device initialization.
- Logical device and queue infrastructure.
- OpenGL context creation through GLX.
- Buffer resource management.
- Initial implementations of buffer copy, fill, and update commands.
- Initial pipeline barrier handling.
- Experimental surface and swapchain infrastructure.
- OpenGL rendering and presentation experiments.

### Verified Development Environment

The project has been tested on:

| Component | Configuration |
|---|---|
| Operating system | Arch Linux |
| GPU | Intel HD Graphics 4600 |
| GPU architecture | Intel Haswell |
| OpenGL backend | Mesa Crocus |
| OpenGL context | OpenGL 4.6 Core |
| Vulkan loader | 1.4.363 |
| Build system | CMake |
| Compiler | GCC |

The Vulkan loader successfully negotiates the ICD interface, and VulkBridge can create an OpenGL 4.6 context on the tested hardware.

Basic loader, WSI, and rendering tests have passed. A manual Xlib presentation test also successfully opened a window and displayed a triangle on the tested system.

This confirms a basic presentation path only; it does not establish complete WSI or swapchain compatibility.

**Important:** Full application compatibility is not established. The project remains experimental and is not ready for general-purpose gaming.

## Building

### Dependencies

The following tools and development components are required:

- CMake
- GCC or another compatible C++ compiler
- OpenGL development libraries
- X11 development libraries
- Vulkan headers and loader
- Git

On Arch Linux, the basic packages can be installed with:

```bash
sudo pacman -S --needed \
    git cmake gcc ninja \
    vulkan-headers vulkan-icd-loader \
    mesa libglvnd libx11
```

### Clone the repository

```bash
git clone https://github.com/Umarochka/VulkBridge.git
cd VulkBridge
```

### Configure and build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j"$(nproc)"
```

### Run tests

```bash
ctest --test-dir build --output-on-failure
```

The exact available tests may change as development progresses.

## Experimental ICD Testing

If the build produces the test ICD manifest and shared library under `build/icd_test/`, they can be selected explicitly:

```bash
export VK_DRIVER_FILES="$PWD/build/icd_test/vogl_icd.json"
export VK_ICD_FILENAMES="$PWD/build/icd_test/vogl_icd.json"
export VOGL_ICD_LIBRARY="$PWD/build/icd_test/VkICD_opengl.so"
export VOGL_LOG_LEVEL=3
export NODEVICE_SELECT=1
```

These variables are intended for development and diagnostic testing. They do not imply that arbitrary Vulkan applications are supported.

## Limitations

VulkBridge is an early-stage experimental project.

Known areas requiring further development include:

- Complete Vulkan API coverage.
- Correct Vulkan memory and resource semantics.
- Graphics pipeline implementation.
- Descriptor sets and pipeline layouts.
- Image and texture resource handling.
- Command buffer execution.
- Vulkan synchronization semantics.
- Broader and more robust WSI surface and swapchain support.
- Complete presentation and window-system integration.
- Compatibility testing with real Vulkan applications.

OpenGL and Vulkan have different execution and synchronization models. Translating between them requires more than mapping individual API calls.

## Contributing

Contributions, testing, bug reports, and technical discussions are welcome.

Before submitting changes:

1. Describe the problem or feature.
2. Keep changes focused and reproducible.
3. Include build and test results.
4. Do not report an API feature as supported unless it has been tested.

Please use GitHub Issues for bug reports and feature requests.

## License

VulkBridge is distributed under the **PolyForm Noncommercial License 1.0.0**.

You may use, study, modify, and redistribute the project under the conditions of the license.

Commercial use is not permitted without separate authorization from the copyright holder.

Copyright (c) 2026 Umarochka
Original repository: https://github.com/Umarochka/VulkBridge

See the [LICENSE](LICENSE) file for the complete terms.

---

# Русский

## О проекте

VulkBridge — экспериментальный Vulkan Installable Client Driver (ICD), предназначенный для трансляции операций Vulkan API в команды OpenGL.

Изначально проект назывался VOGL, но потом оказалось что у Valve есть точно такое же название, и чтобы не путать их в будущем проект был переименован, но в коде до сих пор пишется VOGL, так как изменить в каждом файле VOGL на VulkBridge тяжело

Долгосрочная цель проекта — дать возможность запускать Vulkan-приложения в Linux-системах, где нативная поддержка Vulkan отсутствует или ограничена, используя существующую реализацию OpenGL в качестве графического бэкенда.

На данный момент VulkBridge является исследовательским проектом на ранней стадии разработки. Это не полноценная реализация Vulkan, поэтому запуск произвольных Vulkan-приложений и игр пока не гарантируется.

## Цели проекта

- Создание Vulkan ICD, совместимого с Vulkan Loader.
- Трансляция операций Vulkan в команды OpenGL.
- Использование OpenGL в качестве графического бэкенда.
- Реализация управления ресурсами и выполнения команд.
- Реализация синхронизации и вывода изображения.
- Исследование возможности запуска Vulkan-приложений на оборудовании с ограниченной поддержкой Vulkan.

## Архитектура

Предполагаемая схема работы:

```text
   Vulkan-приложение
          |
          v
     Vulkan Loader
          |
          v
       VOGL ICD
          |
          v
    Трансляция
 Vulkan -> OpenGL
          |
          v
      OpenGL / GLX
          |
          v
     Драйвер GPU
          |
          v
       Видеокарта
```

VulkBridge выступает промежуточным слоем между Vulkan-приложением и системной реализацией OpenGL.

## Текущее состояние разработки

Проект активно разрабатывается. На данный момент реализованы или исследованы следующие компоненты:

- Интеграция с Vulkan Loader и согласование версии ICD-интерфейса.
- Инициализация Vulkan Instance и Physical Device.
- Базовая инфраструктура Logical Device и Queue.
- Создание OpenGL-контекста через GLX.
- Управление буферными ресурсами.
- Начальные реализации команд копирования, заполнения и обновления буферов.
- Начальная обработка Pipeline Barrier.
- Экспериментальная инфраструктура Surface и Swapchain.
- Эксперименты с OpenGL-рендерингом и выводом изображения.

### Проверенная конфигурация разработки

| Компонент | Конфигурация |
|---|---|
| Операционная система | Arch Linux |
| Видеокарта | Intel HD Graphics 4600 |
| Архитектура GPU | Intel Haswell |
| OpenGL-бэкенд | Mesa Crocus |
| OpenGL-контекст | OpenGL 4.6 Core |
| Vulkan Loader | 1.4.363 |
| Система сборки | CMake |
| Компилятор | GCC |

На проверенном оборудовании Vulkan Loader успешно согласует интерфейс ICD, а VulkBridge способен создать контекст OpenGL 4.6.

Базовые тесты загрузчика, WSI и рендеринга пройдены. При отдельном ручном тестировании Xlib Presentation также удалось открыть окно и вывести треугольник на проверенной системе.

Это подтверждает только базовый путь вывода изображения, но не полную совместимость WSI и Swapchain.

**Важно:** совместимость с полноценными Vulkan-приложениями не подтверждена. Проект остаётся экспериментальным и пока не готов к универсальному запуску игр.

## Сборка

### Зависимости

Для сборки необходимы:

- CMake
- GCC или совместимый C++-компилятор
- Библиотеки разработки OpenGL
- Библиотеки разработки X11
- Заголовочные файлы и загрузчик Vulkan
- Git

Установка основных пакетов в Arch Linux:

```bash
sudo pacman -S --needed \
    git cmake gcc ninja \
    vulkan-headers vulkan-icd-loader \
    mesa libglvnd libx11
```

### Клонирование репозитория

```bash
git clone https://github.com/Umarochka/VulkBridge.git
cd VulkBridge
```

### Конфигурация и сборка

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j"$(nproc)"
```

### Запуск тестов

```bash
ctest --test-dir build --output-on-failure
```

Набор доступных тестов может изменяться по мере разработки.

## Экспериментальное тестирование ICD

Если после сборки тестовая библиотека ICD и manifest находятся в `build/icd_test/`, их можно явно указать загрузчику:

```bash
export VK_DRIVER_FILES="$PWD/build/icd_test/vogl_icd.json"
export VK_ICD_FILENAMES="$PWD/build/icd_test/vogl_icd.json"
export VOGL_ICD_LIBRARY="$PWD/build/icd_test/VkICD_opengl.so"
export VOGL_LOG_LEVEL=3
export NODEVICE_SELECT=1
```

Эти переменные предназначены для разработки и диагностического тестирования. Их использование не означает совместимость с произвольными Vulkan-приложениями.

## Известные ограничения

VulkBridge находится на ранней стадии экспериментальной разработки.

Основные направления дальнейшей работы:

- Полноценная реализация Vulkan API.
- Корректная семантика памяти и ресурсов Vulkan.
- Реализация графического конвейера.
- Descriptor Sets и Pipeline Layouts.
- Работа с изображениями и текстурами.
- Выполнение Command Buffer.
- Семантика синхронизации Vulkan.
- Расширение и повышение надёжности поддержки WSI Surface и Swapchain.
- Полноценная интеграция вывода изображения с оконной системой.
- Проверка совместимости с реальными Vulkan-приложениями.

OpenGL и Vulkan используют разные модели выполнения команд и синхронизации. Поэтому для их трансляции недостаточно простого сопоставления отдельных вызовов API.

## Участие в разработке

Приветствуются:

- Предложения по улучшению архитектуры.
- Сообщения об ошибках.
- Тестирование на другом оборудовании.
- Технические обсуждения.
- Исправления и новые реализации Vulkan-функций.

Перед отправкой изменений:

1. Опишите проблему или предлагаемую функцию.
2. Старайтесь делать изменения небольшими и воспроизводимыми.
3. Приложите результаты сборки и тестирования.
4. Не заявляйте о поддержке функции API, если она не была проверена.

Для сообщений об ошибках и предложений используйте GitHub Issues.

## Лицензия

VulkBridge распространяется под лицензией **PolyForm Noncommercial License 1.0.0**.

Разрешается использовать, изучать, изменять и распространять проект в соответствии с условиями лицензии.

Коммерческое использование без отдельного разрешения правообладателя не допускается.

Copyright (c) 2026 Umarochka
Оригинальный репозиторий: https://github.com/Umarochka/VulkBridge

Полный текст условий находится в файле [LICENSE](LICENSE).

## UBO → SSBO (0.2.8, экспериментально)

В версии 0.2.8 добавлен экспериментальный обходной путь для некоторых uniform-блоков,
которые SPIRV-Cross не может представить в std140/std430. Переписчик
`spirv_ubo_to_ssbo.hpp` изменяет декорации SPIR-V `Block` на `BufferBlock`,
добавляет `NonWritable`, а затем pipeline повторно транслируется с привязкой
таких блоков через OpenGL Shader Storage Buffer Objects.

**Ограничения и статус проверки:**
- Текущий регрессионный тест использует SPIR-V 1.0.
- Корректность преобразования для SPIR-V 1.4/1.5 и более новых версий не подтверждена.
- Представление `BufferBlock` с классом хранения `Uniform` имеет ограничения по версии SPIR-V;
  нельзя считать такой переписчик универсальным решением для современных модулей.
- Сохранение исходных смещений и stride-декораций само по себе не доказывает эквивалентность
  Vulkan- и OpenGL-семантики памяти.
- Успешное прохождение теста переписчика не означает совместимость с Dota 2 или другими играми.

Механизм оставлен в коде как исследовательская реализация. Для реального приложения
необходимо отдельно проверять версию SPIR-V, результат валидации модуля и корректность
рендеринга. Полная совместимость Vulkan не заявляется.
