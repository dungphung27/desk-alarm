#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "driver/i2c_master.h"

#define OLED_WIDTH 128
#define OLED_HEIGHT 64
#define OLED_BUFFER_SIZE (OLED_WIDTH * OLED_HEIGHT / 8)

bool oled_init(i2c_master_bus_handle_t bus);
void oled_flush(const uint8_t *framebuffer);
