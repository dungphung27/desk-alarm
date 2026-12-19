#pragma once
#include "app_config.hpp"
#include "driver/i2c_master.h"
#if ENABLE_RTC
void rtc_attach(i2c_master_bus_handle_t bus);
bool rtc_configure();
// 1 valid, 0 OSF/invalid calendar, -1 bus error
int rtc_read(int &seconds, int &day);
bool rtc_set(int seconds, int date);
#endif
