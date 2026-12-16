cmake_minimum_required(VERSION 3.20)
project(VulkBridge VERSION 0.2.8 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Vulkan-код повсеместно читает sType/pNext через VkBaseInStructure*; как в Mesa,
# отключаем strict aliasing, чтобы -O2 не ломал разбор pNext-цепочек.
add_compile_options(-fno-strict-aliasing)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

# ── Зависимости ──────────────────────────────────────────────────────────────
set(OpenGL_GL_PREFERENCE GLVND)
find_package(OpenGL REQUIRED OPTIONAL_COMPONENTS OpenGL GLX)
find_package(X11 REQUIRED)
find_package(Threads REQUIRED)

find_path(VULKAN_HEADERS_DIR NAMES vulkan/vulkan.h REQUIRED)
find_path(SPIRV_CROSS_INCLUDE_DIR NAMES spirv_cross/spirv_cross_c.h REQUIRED)
find_library(SPIRV_CROSS_C_LIBRARY NAMES spirv-cross-c-shared REQUIRED)

# Все GL-функции ядра 4.x экспортирует libOpenGL (GLVND); GLX — libGLX.
set(VOGL_GL_LIBS OpenGL::GL)
if(TARGET OpenGL::OpenGL)
  list(APPEND VOGL_GL_LIBS OpenGL::OpenGL)
endif()
if(TARGET OpenGL::GLX)
  list(APPEND VOGL_GL_LIBS OpenGL::GLX)
endif()

# ── ICD ──────────────────────────────────────────────────────────────────────
set(VOGL_SOURCES
  icd_entry.cpp
  logger.cpp
  formats.cpp
  gl_context.cpp
  instance.cpp
  physical_device.cpp
  vulkan11.cpp
  device.cpp
  memory_buffer.cpp
  image.cpp
  shader.cpp
  pipeline.cpp
  cmd_record.cpp
  cmd_exec.cpp
  sync.cpp
  wsi.cpp
)

add_library(VkICD_opengl SHARED ${VOGL_SOURCES})
set_target_properties(VkICD_opengl PROPERTIES
  PREFIX ""
  OUTPUT_NAME "VkICD_opengl"
  VERSION ${PROJECT_VERSION}
  SOVERSION 1
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON
)

target_compile_options(VkICD_opengl PRIVATE
  -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -march=x86-64
)
target_compile_definitions(VkICD_opengl PRIVATE VK_USE_PLATFORM_XLIB_KHR)
target_include_directories(VkICD_opengl PRIVATE
  ${VULKAN_HEADERS_DIR}
  ${SPIRV_CROSS_INCLUDE_DIR}
  ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(VkICD_opengl PRIVATE
  ${VOGL_GL_LIBS}
  X11::X11
  ${SPIRV_CROSS_C_LIBRARY}
  Threads::Threads
  ${CMAKE_DL_LIBS}
)
# Нерезолвленные символы (например, GL-функции без экспорта) — ошибка линковки,
# а не падение при первом вызове внутри игры.
target_link_options(VkICD_opengl PRIVATE -Wl,--no-undefined)

# ── Изолированный каталог ICD (системные драйверы не трогаем) ───────────────
set(ICD_TEST_DIR "${CMAKE_BINARY_DIR}/icd_test")
file(MAKE_DIRECTORY "${ICD_TEST_DIR}")
configure_file(vogl_icd.json.in "${ICD_TEST_DIR}/vogl_icd.json" @ONLY)
add_custom_command(TARGET VkICD_opengl POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "$<TARGET_FILE:VkICD_opengl>" "${ICD_TEST_DIR}/VkICD_opengl.so"
  COMMENT "Copying VOGL ICD to isolated test directory"
)

# ── Тесты ────────────────────────────────────────────────────────────────────
find_library(VULKAN_LOADER_LIBRARY NAMES vulkan REQUIRED)

add_executable(vogl_probe tests/vogl_probe.cpp)
target_include_directories(vogl_probe PRIVATE ${VULKAN_HEADERS_DIR})
target_link_libraries(vogl_probe PRIVATE ${VULKAN_LOADER_LIBRARY})

# Для render/present тестов нужны шейдеры, собираемые glslangValidator.
find_program(GLSLANG_VALIDATOR NAMES glslangValidator glslang)
set(VOGL_ENV
  "VK_DRIVER_FILES=${ICD_TEST_DIR}/vogl_icd.json"
  "VK_ICD_FILENAMES=${ICD_TEST_DIR}/vogl_icd.json"
)

include(CTest)
if(BUILD_TESTING)
  add_test(NAME vogl_loader_probe COMMAND ${CMAKE_COMMAND} -E env ${VOGL_ENV} "$<TARGET_FILE:vogl_probe>")
  set_tests_properties(vogl_loader_probe PROPERTIES ENVIRONMENT "VOGL_LOG_LEVEL=3")
endif()

# WSI через Vulkan Loader (без glslang): проверка surface/caps/formats/present modes.
# Переписчик SPIR-V UBO→SSBO: только std, без GL/Vulkan/SPIRV-Cross.
add_executable(vogl_spirv_rewrite_test tests/spirv_rewrite_test.cpp)
if(BUILD_TESTING)
  add_test(NAME vogl_spirv_rewrite COMMAND vogl_spirv_rewrite_test)
endif()

add_executable(vogl_wsi_probe tests/vogl_wsi_probe.cpp)
target_include_directories(vogl_wsi_probe PRIVATE ${VULKAN_HEADERS_DIR})
target_link_libraries(vogl_wsi_probe PRIVATE ${VULKAN_LOADER_LIBRARY} X11::X11)
if(BUILD_TESTING)
  add_test(NAME vogl_wsi COMMAND ${CMAKE_COMMAND} -E env ${VOGL_ENV} "VK_LOADER_DEBUG=error,warn"
           "$<TARGET_FILE:vogl_wsi_probe>")
  # Код 77 (нет DISPLAY) — пропуск, а не провал.
  set_tests_properties(vogl_wsi PROPERTIES ENVIRONMENT "VOGL_LOG_LEVEL=2" SKIP_RETURN_CODE 77)
endif()

if(GLSLANG_VALIDATOR)
  set(SHADER_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/tests/shaders")
  set(SHADER_OUT_DIR "${CMAKE_BINARY_DIR}/shaders")
  file(MAKE_DIRECTORY "${SHADER_OUT_DIR}")
  set(SHADER_HEADERS)
  foreach(sh tri.vert tri.frag tex.vert tex.frag comp.comp)
    string(REPLACE "." "_" var "${sh}")
    set(out "${SHADER_OUT_DIR}/${sh}.spv.h")
    add_custom_command(
      OUTPUT "${out}"
      COMMAND ${GLSLANG_VALIDATOR} -V "${SHADER_SRC_DIR}/${sh}" --vn spv_${var} -o "${out}"
      DEPENDS "${SHADER_SRC_DIR}/${sh}"
      COMMENT "glslang: ${sh} -> SPIR-V"
      VERBATIM)
    list(APPEND SHADER_HEADERS "${out}")
  endforeach()
  add_custom_target(vogl_test_shaders DEPENDS ${SHADER_HEADERS})

  add_executable(vogl_render_test tests/vogl_render_test.cpp)
  add_dependencies(vogl_render_test vogl_test_shaders)
  target_include_directories(vogl_render_test PRIVATE ${VULKAN_HEADERS_DIR} "${SHADER_OUT_DIR}")
  target_link_libraries(vogl_render_test PRIVATE ${VULKAN_LOADER_LIBRARY})

  add_executable(vogl_present_test tests/vogl_present_test.cpp)
  add_dependencies(vogl_present_test vogl_test_shaders)
  target_include_directories(vogl_present_test PRIVATE ${VULKAN_HEADERS_DIR} "${SHADER_OUT_DIR}")
  target_link_libraries(vogl_present_test PRIVATE ${VULKAN_LOADER_LIBRARY} X11::X11)

  if(BUILD_TESTING)
    add_test(NAME vogl_render COMMAND ${CMAKE_COMMAND} -E env ${VOGL_ENV} "$<TARGET_FILE:vogl_render_test>")
    set_tests_properties(vogl_render PROPERTIES ENVIRONMENT "VOGL_LOG_LEVEL=2")
  endif()
else()
  message(WARNING "glslangValidator не найден: тесты vogl_render_test/vogl_present_test не будут собраны "
                  "(pacman -S glslang).")
endif()

add_custom_target(show_icd_path
  COMMAND ${CMAKE_COMMAND} -E echo "VK_DRIVER_FILES=${ICD_TEST_DIR}/vogl_icd.json"
)

# ── pNext-регрессии и chain guard (VulkBridge 0.2.3) ─────────────────────────
add_library(vb_chain_guard SHARED tools/vb_chain_guard.cpp)
target_include_directories(vb_chain_guard PRIVATE ${VULKAN_HEADERS_DIR})
target_link_libraries(vb_chain_guard PRIVATE ${CMAKE_DL_LIBS})

add_executable(vb_pnext_test tests/vb_pnext_test.cpp)
target_include_directories(vb_pnext_test PRIVATE ${VULKAN_HEADERS_DIR})
target_link_libraries(vb_pnext_test PRIVATE ${CMAKE_DL_LIBS})
if(BUILD_TESTING)
  add_test(NAME vb_pnext_chain COMMAND vb_pnext_test)
  add_test(NAME vb_pnext_create_device COMMAND vb_pnext_test "$<TARGET_FILE:VkICD_opengl>")
  set_tests_properties(vb_pnext_chain vb_pnext_create_device PROPERTIES TIMEOUT 30)
endif()
