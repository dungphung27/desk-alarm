#pragma once
#include <cstdint>
#include "esp_err.h"
using gpio_num_t = int;
constexpr int GPIO_NUM_0 = 0, GPIO_NUM_1 = 1, GPIO_NUM_3 = 3,
    GPIO_NUM_4 = 4, GPIO_NUM_5 = 5, GPIO_NUM_6 = 6,
    GPIO_NUM_7 = 7, GPIO_NUM_9 = 9, GPIO_NUM_10 = 10,
    GPIO_NUM_18 = 18;
constexpr int GPIO_MODE_INPUT = 0;
constexpr int GPIO_PULLUP_ENABLE = 1;
constexpr int GPIO_PULLDOWN_DISABLE = 0;
constexpr int GPIO_INTR_DISABLE = 0, GPIO_INTR_ANYEDGE = 3;
struct gpio_config_t {
    uint64_t pin_bit_mask;
    int mode, pull_up_en, pull_down_en, intr_type;
};
using gpio_isr_t = void (*)(void *);
esp_err_t gpio_config(const gpio_config_t *);
esp_err_t gpio_install_isr_service(int);
esp_err_t gpio_isr_handler_add(gpio_num_t pin, gpio_isr_t fn, void *arg);
esp_err_t gpio_set_intr_type(gpio_num_t pin, int type);
esp_err_t gpio_intr_enable(gpio_num_t pin);
esp_err_t gpio_intr_disable(gpio_num_t pin);
int gpio_get_level(gpio_num_t pin);
