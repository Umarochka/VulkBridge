# VulkBridge 0.2.3: зависание Dota 2 в vkCreateDevice

Первопричина: цикл VkDeviceCreateInfo -> Vulkan11Features -> Vulkan12Features -> Vulkan11Features
существует в памяти приложения ДО вызова ICD: стек зависания заканчивается в trampoline
vkCreateDevice в libvulkan.so.1, управление в VkICD_opengl.so не передаётся. ICD нигде не пишет
в pNext структур приложения (проверено: единственная запись pNext — в собственную копию в image.cpp).
Цикл строит Source 2 (повторное добавление Vulkan11Features в цепочку). Вероятный триггер:
VulkBridge объявляет apiVersion 1.1, а Vulkan11/12Features допустимы только при apiVersion >= 1.2.

Исправления:
* vb_pnext.hpp — обход pNext с обнаружением повторного узла и лимитом 256 узлов; применён во всех
  7 обходах ICD (device.cpp, vulkan11.cpp).
* vkGetPhysicalDeviceFeatures2 честно заполняет Vulkan11/12/13Features (всё VK_FALSE, кроме
  samplerMirrorClampToEdge); vkCreateDevice принимает эти структуры и возвращает
  VK_ERROR_FEATURE_NOT_PRESENT на неподдерживаемые фичи.
* tools/vb_chain_guard.so — LD_PRELOAD-shim перед loader: печатает цепочку, на время вызова
  разрывает только обратную ссылку и восстанавливает её после. VB_CHAIN_GUARD=log — только лог.
* tests/vb_pnext_test.cpp — регрессионные тесты (CTest: vb_pnext_chain, vb_pnext_create_device).
