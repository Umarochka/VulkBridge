#pragma once
#include "vogl_objects.hpp"

// ─────────────────────────────────────────────────────────────────────────────
// vulkan11.hpp — общие таблицы расширений и проверки pNext-структур Vulkan 1.1
// ─────────────────────────────────────────────────────────────────────────────

// Расширения, которые VulkBridge объявляет (и принимает при создании).
const std::vector<VkExtensionProperties>& vogl_instance_extension_list();
const std::vector<VkExtensionProperties>& vogl_device_extension_list();
bool vogl_instance_extension_supported(const char* name);
bool vogl_device_extension_supported(const char* name);

// true, если sType — структура фич ядра 1.1, которую CreateDevice обязан понимать.
bool vogl_is_core11_feature_struct(VkStructureType type);
// false, если приложение включает фичу, которой нет (multiview, 16-bit storage, ...).
// *what получает имя первой неподдерживаемой фичи.
bool vogl_core11_features_supported(const VkBaseInStructure* node, const char** what);
