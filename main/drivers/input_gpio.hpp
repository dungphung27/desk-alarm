#pragma once

#include <stdint.h>
#include "app_config.hpp"
#include "freertos/FreeRTOS.h"

// Mot phan tu trong Input Queue: chan GPIO, muc logic, thoi diem ngat.
// Voi CLK/DT, level chua hai bit A/B cua encoder.
struct input_edge_t {
    gpio_num_t pin;
    int level;
    int64_t time_us;
};

bool input_gpio_init(void);
void input_gpio_enable(void);
void input_gpio_disable(void);
bool input_gpio_receive(input_edge_t *edge, TickType_t wait);
void input_gpio_clear(void);
uint32_t input_gpio_dropped(void);
int input_gpio_encoder_level(void);
