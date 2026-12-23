#pragma once
#include "freertos/FreeRTOS.h"
using SemaphoreHandle_t=void*;
inline SemaphoreHandle_t xSemaphoreCreateMutex(){return reinterpret_cast<void*>(1);}
inline int xSemaphoreTake(SemaphoreHandle_t,TickType_t){return 1;}
inline void xSemaphoreGive(SemaphoreHandle_t){}
