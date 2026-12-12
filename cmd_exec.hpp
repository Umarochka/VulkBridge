#pragma once
#include "vogl_commands.hpp"

// Воспроизводит записанные команды командного буфера через OpenGL.
// Вызывать только под VoglGLScope (контекст устройства должен быть current).
void vogl_execute_command_buffer(VoglDevice* dev, const VoglCommandBuffer* cb);

// Чтение результатов запросов (общая логика для vkGetQueryPoolResults и
// vkCmdCopyQueryPoolResults). Под GL scope.
// Возвращает true, если результат доступен; при wait=true блокируется.
bool vogl_query_result(VoglQueryPool* pool, uint32_t index, bool wait, uint64_t* value);
