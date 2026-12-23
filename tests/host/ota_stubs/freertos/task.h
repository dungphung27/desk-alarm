#pragma once
#include "freertos/FreeRTOS.h"
constexpr int pdPASS=1;
inline void vTaskDelay(TickType_t){}
inline int xTaskCreate(void(*)(void*),const char*,unsigned,void*,unsigned,void*){return pdPASS;}
