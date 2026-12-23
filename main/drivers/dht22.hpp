#pragma once
#include "app_config.hpp"
#include "app_state.hpp"
#if ENABLE_DHT22
void dht22_init(void);
sensor_sample_t dht22_read(void);
#endif
