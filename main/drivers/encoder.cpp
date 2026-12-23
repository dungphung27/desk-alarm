#include "encoder.hpp"
#include "app_config.hpp"
#include <stdint.h>
#include "freertos/queue.h"
#include "driver/gpio.h"
#include "esp_err.h"

static QueueHandle_t edges{};
static uint8_t previous;
static int accumulator;

static uint8_t read_ab(void)
{
    return (gpio_get_level(ENC_A) << 1) | gpio_get_level(ENC_B);
}

static void enc_isr(void *arg)
{
    (void)arg;
    uint8_t ab = read_ab();
    BaseType_t w = pdFALSE;
    xQueueSendFromISR(edges, &ab, &w);
    if (w) portYIELD_FROM_ISR();
}

bool encoder_init(void)
{
    edges = xQueueCreate(128, sizeof(uint8_t));
    if (!edges) return false;
    gpio_config_t config{};
    config.pin_bit_mask = (1ULL << ENC_A) | (1ULL << ENC_B);
    config.mode = GPIO_MODE_INPUT;
    config.pull_up_en = GPIO_PULLUP_ENABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&config));
    previous = read_ab();
    accumulator = 0;
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    ESP_ERROR_CHECK(gpio_set_intr_type(ENC_A, GPIO_INTR_ANYEDGE));
    ESP_ERROR_CHECK(gpio_set_intr_type(ENC_B, GPIO_INTR_ANYEDGE));
    ESP_ERROR_CHECK(gpio_isr_handler_add(ENC_A, enc_isr, nullptr));
    ESP_ERROR_CHECK(gpio_isr_handler_add(ENC_B, enc_isr, nullptr));
    return true;
}

int encoder_wait_step(TickType_t wait)
{
    static constexpr int8_t lut[] = {0,1,-1,0,-1,0,0,1,1,0,0,-1,0,-1,1,0};
    uint8_t ab;
    if (xQueueReceive(edges, &ab, wait) != pdTRUE) return 0;
    if ((previous ^ ab) == 3) accumulator = 0;
    else accumulator += lut[(previous << 2) | ab] * ENCODER_DIR;
    previous = ab;
    if (accumulator >= ENCODER_STEPS) { accumulator = 0; return 1; }
    if (accumulator <= -ENCODER_STEPS) { accumulator = 0; return -1; }
    return 0;
}
