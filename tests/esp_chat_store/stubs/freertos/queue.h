#pragma once

// Declarations only. The fixture exercises real event values without a task.
#include "freertos/FreeRTOS.h"
#include <cstddef>

using QueueHandle_t = void*;
constexpr BaseType_t pdPASS = 1;
QueueHandle_t xQueueCreate(std::size_t, std::size_t);
BaseType_t xQueueSend(QueueHandle_t, const void*, TickType_t);
BaseType_t xQueueReceive(QueueHandle_t, void*, TickType_t);
std::size_t uxQueueMessagesWaiting(QueueHandle_t);
void vQueueDelete(QueueHandle_t);
