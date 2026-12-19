#include "dht22.hpp"
#if ENABLE_DHT22
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_timer.h"

void dht22_init(void)
{
    gpio_config_t c{};
    c.pin_bit_mask = 1ULL << DHT_PIN;
    c.mode = GPIO_MODE_INPUT_OUTPUT_OD;
    c.pull_up_en = GPIO_PULLUP_ENABLE;
    c.pull_down_en = GPIO_PULLDOWN_DISABLE;
    c.intr_type = GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&c));
    gpio_set_level(DHT_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(2500));
}

// V3 bit-banged reader. All waits are bounded; checksum is verified.
// Consider RMT for production under Wi-Fi load.
static bool wait_level(int level, int timeout_us)
{
    int64_t start = esp_timer_get_time();
    while (gpio_get_level(DHT_PIN) != level) {
        if (esp_timer_get_time() - start >= timeout_us) return false;
    }
    return true;
}

sensor_sample_t dht22_read(void)
{
    sensor_sample_t s{};
    uint8_t data[5] = {0};
    gpio_set_level(DHT_PIN, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(DHT_PIN, 1);
    if (!wait_level(0,150) || !wait_level(1,150) || !wait_level(0,150)) return s;
    for (int i = 0; i < 40; i++) {
        if (!wait_level(1,120)) return s;
        int64_t start = esp_timer_get_time();
        if (!wait_level(0,120)) return s;
        int64_t width = esp_timer_get_time() - start;
        data[i/8] = (uint8_t)((data[i/8] << 1) | (width > 48));
    }
    if ((uint8_t)(data[0]+data[1]+data[2]+data[3]) != data[4]) return s;
    s.hum10 = (data[0] << 8) | data[1];
    s.temp10 = ((data[2] & 0x7f) << 8) | data[3];
    if (data[2] & 0x80) s.temp10 = -s.temp10;
    s.ok = s.hum10 <= 1000 && s.temp10 >= -400 && s.temp10 <= 800;
    return s;
}
#endif
