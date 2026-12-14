#!/usr/bin/env bash
# ─────────────────────────────────────────────────────────────────────────────
# loader_bisect — отвечает на вопрос «проблема в VOGL или в связке loader/окружение?»
#
# Собирает крошечный mock-ICD (БЕЗ заголовков Vulkan, ABI описан вручную) и
# приложение, вызывающее vkGetPhysicalDeviceSurfaceSupportKHR через ваш
# libvulkan.so.1. Если loader вызывает mock-ICD, а VOGL — нет, виноват VOGL.
# Если не вызывает даже mock — проблема в loader/слоях/окружении, а не в VOGL.
#
# Использование:  tools/loader_bisect/run.sh        (нужен только gcc)
# Результат:      tools/loader_bisect/out/*.log — приложите их к отчёту.
# ─────────────────────────────────────────────────────────────────────────────
set -u
cd "$(dirname "${BASH_SOURCE[0]}")"
OUT="$PWD/out"; mkdir -p "$OUT"
CC="${CC:-gcc}"

"$CC" -shared -fPIC -O1 -o "$OUT/libmock_icd.so" mock_icd.c || { echo "не удалось собрать mock_icd"; exit 2; }
"$CC" -O1 -o "$OUT/app" app.c -ldl                           || { echo "не удалось собрать app"; exit 2; }
cat > "$OUT/icd.json" <<JSON
{"file_format_version":"1.0.0","ICD":{"library_path":"$OUT/libmock_icd.so","api_version":"1.0.0"}}
JSON

verdict=0
run_case() {   # $1=имя  $2...=дополнительные env
  local name="$1"; shift
  local log="$OUT/$name.log"
  env "$@" VK_DRIVER_FILES="$OUT/icd.json" VK_ICD_FILENAMES="$OUT/icd.json" \
      VK_LOADER_DEBUG="${VK_LOADER_DEBUG:-error,warn,driver}" "$OUT/app" >"$log" 2>&1
  if grep -q "\[MOCK-ICD\] vkGetPhysicalDeviceSurfaceSupportKHR" "$log" && grep -q "supported=1" "$log"; then
    printf '  %-34s loader ВЫЗВАЛ ICD, supported=1\n' "$name"
  else
    printf '  %-34s loader НЕ дошёл до ICD (см. %s)\n' "$name" "$log"; verdict=1
  fi
}

echo "Loader: $(ldconfig -p 2>/dev/null | grep -m1 'libvulkan.so.1' || echo 'libvulkan.so.1 (путь неизвестен)')"
echo "Сценарии mock-ICD:"
run_case "A_loader_owned_surface"  MOCK_X=1
run_case "B_icd_owned_surface"     MOCK_ICD_OWN_SURFACE=1
run_case "C_vogl_like_quirks_A"    MOCK_VOGL_QUIRKS=1
run_case "D_vogl_like_quirks_B"    MOCK_VOGL_QUIRKS=1 MOCK_ICD_OWN_SURFACE=1
echo
if [[ $verdict -eq 0 ]]; then
  echo "ВЕРДИКТ: loader корректно вызывает WSI-функции ICD → если с VOGL supported=0,"
  echo "         причина в самом VOGL: пришлите 'VK_LOADER_DEBUG=all ./vogl.sh wsi' (logs/wsi.log)."
else
  echo "ВЕРДИКТ: loader не вызывает даже эталонный mock-ICD → проблема в loader/слоях/окружении."
  echo "         Пришлите out/*.log, версию loader-а (pacman -Q vulkan-icd-loader) и список слоёв"
  echo "         (ls /usr/share/vulkan/implicit_layer.d ~/.local/share/vulkan/implicit_layer.d)."
fi
exit $verdict
