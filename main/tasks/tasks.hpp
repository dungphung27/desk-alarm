#pragma once
#include "app_config.hpp"
void input_buttons_init(void);
void input_task(void *arg);
void clock_task(void *arg);
void display_task(void *arg);
void alarm_task(void *arg);
#if ENABLE_DHT22
void sensor_task(void *arg);
#endif
