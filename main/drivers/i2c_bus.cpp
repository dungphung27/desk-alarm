#include "i2c_bus.hpp"
#include "app_config.hpp"
#include "esp_err.h"

i2c_master_bus_handle_t clock_i2c_bus_init(void)
{
    i2c_master_bus_handle_t bus;
    i2c_master_bus_config_t config{};
    config.i2c_port = I2C_NUM_0;
    config.sda_io_num = SDA;
    config.scl_io_num = SCL;
    config.clk_source = I2C_CLK_SRC_DEFAULT;
    config.glitch_ignore_cnt = 7;
    config.flags.enable_internal_pullup = true;
    ESP_ERROR_CHECK(i2c_new_master_bus(&config, &bus));
    return bus;
}
