#pragma once
#include <cstddef>
#include "FreeRTOS.h"
struct MockQueue;
using QueueHandle_t = MockQueue *;
QueueHandle_t xQueueCreate(UBaseType_t length, size_t size);
BaseType_t xQueueSendFromISR(QueueHandle_t queue, const void *data, BaseType_t *wake);
BaseType_t xQueueReceive(QueueHandle_t queue, void *data, TickType_t wait);
BaseType_t xQueueReset(QueueHandle_t queue);
