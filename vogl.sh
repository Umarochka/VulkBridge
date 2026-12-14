#!/usr/bin/env bash
set -Eeuo pipefail

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$ROOT/build"
REPORT_DIR="$ROOT/reports"
LOG_DIR="$ROOT/logs"
mkdir -p "$REPORT_DIR" "$LOG_DIR"

PKGS=(gcc make cmake ninja pkgconf vulkan-headers vulkan-icd-loader libglvnd libx11 libxext spirv-cross glslang mesa mesa-utils vulkan-tools)

say() { printf '\n\033[1;36m[VulkBridge]\033[0m %s\n' "$*"; }
fail() { printf '\n\033[1;31m[VulkBridge ERROR]\033[0m %s\n' "$*" >&2; exit 1; }

check_arch() {
  [[ -r /etc/arch-release ]] || fail "Этот автоматизатор рассчитан на Arch Linux."
  command -v pacman >/dev/null 2>&1 || fail "Не найден pacman."
}

missing_packages() {
  local p
  for p in "${PKGS[@]}"; do
    pacman -Q "$p" >/dev/null 2>&1 || printf '%s\n' "$p"
  done
}

setup() {
  check_arch
  local missing
  missing="$(missing_packages)"
  if [[ -z "$missing" ]]; then
    say "Все пакеты из списка зависимостей уже установлены."
    return 0
  fi
  say "Не установлены следующие пакеты:"
  printf '  %s\n' $missing
  printf '\n'
  read -r -p "Установить их через pacman? [y/N] " answer
  [[ "$answer" =~ ^[YyДд]$ ]] || fail "Установка отменена. Ничего не изменено."
  sudo pacman -S --needed $missing
}

build() {
  command -v cmake >/dev/null 2>&1 || fail "Нет cmake. Сначала запусти ./vogl.sh setup."
  command -v ninja >/dev/null 2>&1 || fail "Нет ninja. Сначала запусти ./vogl.sh setup."
  say "Конфигурация CMake..."
  set +e
  cmake -S "$ROOT" -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    2>&1 | tee "$LOG_DIR/cmake-configure.log"
  local configure_rc=${PIPESTATUS[0]}
  set -e
  if [[ $configure_rc -ne 0 ]]; then
    say "Ошибка конфигурации CMake (код $configure_rc). Сборка отменена."
    return "$configure_rc"
  fi

  say "Сборка..."
  set +e
  cmake --build "$BUILD_DIR" --parallel "$(nproc)" \
    2>&1 | tee "$LOG_DIR/build.log"
  local build_rc=${PIPESTATUS[0]}
  set -e
  if [[ $build_rc -ne 0 ]]; then
    say "Сборка завершилась с ошибкой (код $build_rc). Тесты ICD запускаться не будут."
    return "$build_rc"
  fi
  if [[ ! -f "$BUILD_DIR/icd_test/VkICD_opengl.so" ]]; then
    say "Сборка сообщила об успехе, но ICD-библиотека отсутствует."
    return 1
  fi
  say "Сборка завершена. ICD manifest: $BUILD_DIR/icd_test/vogl_icd.json"
}

test_project() {
  [[ -x "$BUILD_DIR/vogl_probe" ]] || fail "Не найден vogl_probe. Сначала запусти ./vogl.sh build."
  [[ -x "$BUILD_DIR/vogl_render_test" ]] || say "vogl_render_test не собран (нужен пакет glslang) — будет пропущен."
  if [[ -z "${DISPLAY:-}" ]]; then
    say "DISPLAY не задан. ICD пока использует GLX/X11; тест может завершиться ошибкой."
  fi
  say "Запуск тестов с изолированным ICD (системные драйверы не изменяются)..."
  set +e
  ctest --test-dir "$BUILD_DIR" --output-on-failure -V 2>&1 | tee "$LOG_DIR/test.log"
  local rc=${PIPESTATUS[0]}
  set -e
  return "$rc"
}

report() {
  local stamp out
  stamp="$(date +%Y%m%d_%H%M%S)"
  out="$REPORT_DIR/vogl_report_${stamp}.txt"
  {
    echo "VulkBridge diagnostic report"
    echo "Generated: $(date --iso-8601=seconds)"
    echo "Project: $ROOT"
    echo
    echo "=== SYSTEM ==="
    uname -a
    [[ -r /etc/os-release ]] && cat /etc/os-release
    echo
    echo "=== DISPLAY ==="
    printf 'DISPLAY=%s\n' "${DISPLAY:-<unset>}"
    printf 'XDG_SESSION_TYPE=%s\n' "${XDG_SESSION_TYPE:-<unset>}"
    echo
    echo "=== OPENGL ==="
    if command -v glxinfo >/dev/null 2>&1; then glxinfo -B 2>&1; else echo "glxinfo not installed"; fi
    echo
    echo "=== VULKAN ==="
    if command -v vulkaninfo >/dev/null 2>&1; then vulkaninfo --summary 2>&1; else echo "vulkaninfo not installed"; fi
    echo
    echo "=== RELEVANT PACKAGES ==="
    pacman -Q mesa libglvnd vulkan-headers vulkan-icd-loader spirv-cross cmake ninja 2>&1 || true
    echo
    echo "=== CMAKE CONFIGURE LOG ==="
    cat "$LOG_DIR/cmake-configure.log" 2>/dev/null || true
    echo
    echo "=== BUILD LOG ==="
    cat "$LOG_DIR/build.log" 2>/dev/null || true
    echo
    echo "=== TEST LOG ==="
    cat "$LOG_DIR/test.log" 2>/dev/null || true
    echo
    echo "=== ICD MANIFEST ==="
    cat "$BUILD_DIR/icd_test/vogl_icd.json" 2>/dev/null || true
    echo
    echo "=== EXPORTED ICD SYMBOLS ==="
    if [[ -f "$BUILD_DIR/icd_test/VkICD_opengl.so" ]]; then
      nm -D --defined-only "$BUILD_DIR/icd_test/VkICD_opengl.so" 2>&1 | grep -E 'vk_icd|vk[A-Z]' || true
      echo
      ldd "$BUILD_DIR/icd_test/VkICD_opengl.so" 2>&1 || true
    else
      echo "ICD shared library not built"
    fi
  } > "$out"
  say "Отчёт создан: $out"
  printf '%s\n' "$out"
}

# Ручной запуск: ./vogl.sh render | present | vulkaninfo
run_bin() {
  local bin="$1"; shift
  [[ -x "$BUILD_DIR/$bin" ]] || fail "Не найден $bin. Сначала ./vogl.sh build (для render/present нужен glslang)."
  VK_DRIVER_FILES="$BUILD_DIR/icd_test/vogl_icd.json" \
  VK_ICD_FILENAMES="$BUILD_DIR/icd_test/vogl_icd.json" \
  VOGL_LOG_LEVEL="${VOGL_LOG_LEVEL:-2}" \
    "$BUILD_DIR/$bin" "$@"
}

# WSI строго через loader, с полной диагностикой (лог: logs/wsi.log).
run_wsi() {
  [[ -x "$BUILD_DIR/vogl_wsi_probe" ]] || fail "Не найден vogl_wsi_probe. Сначала ./vogl.sh build."
  say "WSI через Vulkan Loader; лог: $LOG_DIR/wsi.log"
  set +e
  VK_DRIVER_FILES="$BUILD_DIR/icd_test/vogl_icd.json" \
  VK_ICD_FILENAMES="$BUILD_DIR/icd_test/vogl_icd.json" \
  VK_LOADER_DEBUG="${VK_LOADER_DEBUG:-error,warn,driver}" \
  VOGL_LOG_LEVEL=3 VOGL_LOG_CALLS=1 \
    "$BUILD_DIR/vogl_wsi_probe" 2>&1 | tee "$LOG_DIR/wsi.log"
  local rc=${PIPESTATUS[0]}
  set -e
  if ! grep -q "SurfaceSupport:" "$LOG_DIR/wsi.log"; then
    say "В логе нет строки 'SurfaceSupport:' от ICD → вызов loader-а НЕ дошёл до VulkBridge. Запусти ./vogl.sh bisect."
  fi
  return "$rc"
}

run_probe() {
  [[ -x "$BUILD_DIR/vogl_probe" ]] || fail "Сначала запусти ./vogl.sh build."
  VK_DRIVER_FILES="$BUILD_DIR/icd_test/vogl_icd.json" \
  VK_ICD_FILENAMES="$BUILD_DIR/icd_test/vogl_icd.json" \
  VK_LOADER_DEBUG=all \
  VOGL_LOG_LEVEL=3 VOGL_LOG_CALLS=1 \
    "$BUILD_DIR/vogl_probe"
}

clean() {
  say "Удаляю только локальные build/logs/reports. Исходники не затрагиваются."
  rm -rf -- "$BUILD_DIR" "$LOG_DIR" "$REPORT_DIR"
  mkdir -p "$LOG_DIR" "$REPORT_DIR"
}

usage() {
  cat <<USAGE
Использование: ./vogl.sh <команда>
  setup      Проверить и при согласии установить зависимости Arch Linux
  build      Конфигурировать CMake и собрать ICD + probe
  test       Запустить CTest через изолированный ICD manifest
  probe      Запустить диагностическую Vulkan-программу вручную
  render     Offscreen-тесты рендера (треугольник, текстура, compute)
  present    Тест окна/swapchain (3 секунды, нужен DISPLAY)
  wsi        WSI строго через Vulkan Loader + подробный лог (logs/wsi.log)
  bisect     Эталонный mock-ICD: loader виноват или VulkBridge? (нужен только gcc)
  vulkaninfo vulkaninfo --summary через изолированный ICD
  game       Запустить приложение через ICD: ./vogl.sh game <команда...>
  report     Создать диагностический отчёт для отправки в ChatGPT
  all        setup -> build -> test -> report (отчёт создаётся и при ошибке теста)
  clean      Удалить build/logs/reports, не трогая исходники
USAGE
}

case "${1:-}" in
  setup) setup ;;
  build) build ;;
  test) test_project ;;
  probe) run_probe ;;
  render) run_bin vogl_render_test ;;
  present) run_bin vogl_present_test ;;
  wsi) run_wsi ;;
  bisect) "$ROOT/tools/loader_bisect/run.sh" ;;
  vulkaninfo)
    VK_DRIVER_FILES="$BUILD_DIR/icd_test/vogl_icd.json" VK_ICD_FILENAMES="$BUILD_DIR/icd_test/vogl_icd.json" \
      vulkaninfo --summary ;;
  game)
    shift
    [[ $# -gt 0 ]] || fail "Укажи команду: ./vogl.sh game <команда...>"
    VK_DRIVER_FILES="$BUILD_DIR/icd_test/vogl_icd.json" VK_ICD_FILENAMES="$BUILD_DIR/icd_test/vogl_icd.json" \
    VOGL_LOG_LEVEL="${VOGL_LOG_LEVEL:-2}" "$@" ;;
  report) report ;;
  all)
    setup
    build_rc=0
    test_rc=0
    if build; then
      if test_project; then
        test_rc=0
      else
        test_rc=$?
      fi
    else
      build_rc=$?
      test_rc=$build_rc
    fi
    report || true
    if [[ $build_rc -ne 0 ]]; then exit "$build_rc"; fi
    exit "$test_rc"
    ;;
  clean) clean ;;
  *) usage; exit 2 ;;
esac
