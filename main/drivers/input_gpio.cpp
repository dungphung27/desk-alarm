#include "input_gpio.hpp"
#include "esp_err.h"
#include "esp_timer.h"
#include "freertos/queue.h"

static QueueHandle_t input_queue = nullptr;
static portMUX_TYPE drop_lock = portMUX_INITIALIZER_UNLOCKED;
static uint32_t dropped_edges = 0;

static gpio_num_t input_pins[] = {
    ENC_A, ENC_B, ENC_SW, BOOT_SW,
#if ENABLE_EXTERNAL_BUTTON
    SNOOZE_SW,
#endif
};

static const int pin_count = sizeof(input_pins) / sizeof(input_pins[0]);

int input_gpio_encoder_level(void)
{
    int a = gpio_get_level(ENC_A);
    int b = gpio_get_level(ENC_B);
    return (a << 1) | b;
}

// ISR chi ghi nhan canh tin hieu. Khong chong doi, delay hay xu ly FSM.
static void input_isr(void *arg)
{
    gpio_num_t pin = *static_cast<gpio_num_t *>(arg);

    input_edge_t edge = {};
    edge.pin = pin;
    edge.time_us = esp_timer_get_time();

    if (pin == ENC_A || pin == ENC_B) {
        edge.level = input_gpio_encoder_level();
    } else {
        edge.level = gpio_get_level(pin);
    }

    BaseType_t wake = pdFALSE;

    if (xQueueSendFromISR(input_queue, &edge, &wake) != pdTRUE) {
        portENTER_CRITICAL_ISR(&drop_lock);
        dropped_edges++;
        portEXIT_CRITICAL_ISR(&drop_lock);
    }

    if (wake == pdTRUE) {
        portYIELD_FROM_ISR();
    }
}

bool input_gpio_init(void)
{
    input_queue = xQueueCreate(128, sizeof(input_edge_t));
    if (input_queue == nullptr) {
        return false;
    }

    gpio_config_t config = {};
    config.pin_bit_mask = 0;
    for (int i = 0; i < pin_count; i++) {
        config.pin_bit_mask |= 1ULL << input_pins[i];
    }
    config.mode = GPIO_MODE_INPUT;
    config.pull_up_en = GPIO_PULLUP_ENABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&config));

    // RTC dung chung ISR service nay, khong cai lai service.
    ESP_ERROR_CHECK(gpio_install_isr_service(0));

    for (int i = 0; i < pin_count; i++) {
        gpio_num_t pin = input_pins[i];
        ESP_ERROR_CHECK(gpio_isr_handler_add(pin, input_isr, &input_pins[i]));
        ESP_ERROR_CHECK(gpio_intr_disable(pin));
        ESP_ERROR_CHECK(gpio_set_intr_type(pin, GPIO_INTR_ANYEDGE));
    }

    // InputTask khoi tao trang thai ban dau truoc khi mo ngat.
    return true;
}

void input_gpio_enable(void)
{
    for (int i = 0; i < pin_count; i++) {
        ESP_ERROR_CHECK(gpio_intr_enable(input_pins[i]));
    }
}

void input_gpio_disable(void)
{
    for (int i = 0; i < pin_count; i++) {
        ESP_ERROR_CHECK(gpio_intr_disable(input_pins[i]));
    }
}

bool input_gpio_receive(input_edge_t *edge, TickType_t wait)
{
    return xQueueReceive(input_queue, edge, wait) == pdTRUE;
}

void input_gpio_clear(void)
{
    xQueueReset(input_queue);
}

uint32_t input_gpio_dropped(void)
{
    portENTER_CRITICAL(&drop_lock);
    uint32_t count = dropped_edges;
    portEXIT_CRITICAL(&drop_lock);
    return count;
}
