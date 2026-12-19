#include "oled.hpp"
#include "app_config.hpp"
#include <string.h>
#include "esp_err.h"
#include "esp_log.h"

static constexpr const char *TAG = "OLED";
static i2c_master_dev_handle_t oled{};

static void oled_write(const uint8_t *data, size_t size)
{
    ESP_ERROR_CHECK(i2c_master_transmit(oled, data, size, 1000));
}

bool oled_init(i2c_master_bus_handle_t bus)
{
    int addr = 0;
    for (int a = 0x3c; a <= 0x3d; a++) {
        if (i2c_master_probe(bus, a, 50) == ESP_OK) {
            addr = a;
            break;
        }
    }
    if (!addr) {
        ESP_LOGE(TAG, "OLED not found (0x3C/0x3D)");
        return false;
    }
    i2c_device_config_t config{};
    config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    config.device_address = static_cast<uint16_t>(addr);
    config.scl_speed_hz = I2C_FREQ;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &config, &oled));
    // SSD1309 128x64 initialization.
    const uint8_t cmd[] = {
        0x00,
        0xfd, 0x12,
        0xae,
        0xd5, 0xa0,
        0xa8, 0x3f,
        0xd3, 0x00,
        0x40,
        0x20, 0x00,
        0xa1,
        0xc8,
        0xda, 0x12,
        0x81, 0x6f,
        0xd9, 0xd3,
        0xdb, 0x20,
        0xa4,
        0xa6,
        0x2e,
        0xaf
    };
    oled_write(cmd, sizeof cmd);
    ESP_LOGI(TAG, "SSD1309 at 0x%02X", addr);
    return true;
}

void oled_flush(const uint8_t *framebuffer)
{
    const uint8_t cmd[] = {0, 0x21, 0, 127, 0x22, 0, 7};
    oled_write(cmd, sizeof cmd);
    uint8_t tx[OLED_WIDTH + 1];
    tx[0] = 0x40;
    for (int p = 0; p < OLED_HEIGHT / 8; p++) {
        memcpy(tx + 1, framebuffer + p * OLED_WIDTH, OLED_WIDTH);
        oled_write(tx, sizeof tx);
    }
}
