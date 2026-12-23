#pragma once
#include <cstdint>
using TickType_t=uint32_t;
constexpr TickType_t portMAX_DELAY=0xffffffffu;
#define pdMS_TO_TICKS(ms) ((TickType_t)((ms)/10))
