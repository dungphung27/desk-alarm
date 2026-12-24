#pragma once
#include "driver/gpio.h"

// Hardware pinout (PCB final).
#define SDA GPIO_NUM_4
#define SCL GPIO_NUM_5
#define ENC_A GPIO_NUM_3
#define ENC_B GPIO_NUM_0
#define ENC_SW GPIO_NUM_1
#define BOOT_SW GPIO_NUM_9
#define DHT_PIN GPIO_NUM_7
#define RTC_SQW GPIO_NUM_6
#define BUZZER_PIN GPIO_NUM_10
#define SNOOZE_SW GPIO_NUM_18
#ifndef ENABLE_RTC
#define ENABLE_RTC 1
#endif
#ifndef ENABLE_EXTERNAL_BUTTON
#define ENABLE_EXTERNAL_BUTTON 1
#endif
// Enable ONLY after fitting a transistor driver and checking buzzer rating.
#ifndef ENABLE_BUZZER
#define ENABLE_BUZZER 1
#endif
// User confirmed a passive buzzer; generate tones with LEDC.
#ifndef BUZZER_ACTIVE
#define BUZZER_ACTIVE 0
#endif
#define I2C_FREQ 400000
#define ENCODER_STEPS 4
#define ENCODER_DIR 1
#define UI_VOLUME_DEFAULT 20
#define ALARM_VOLUME_DEFAULT 100
#define ALARM_HZ_DEFAULT 3000
#define ALARM_HZ_MIN 1500
#define ALARM_HZ_MAX 6000
#define ENCODER_REVERSED_DEFAULT 0

// Timing and application defaults.
#ifndef ENABLE_DHT22
#define ENABLE_DHT22 1
#endif
#define FOCUS_DEFAULT_MIN 25
#ifndef SNOOZE_SECONDS
#define SNOOZE_SECONDS 300
#endif
#define CLOCK_START_SECONDS 45000
#ifndef ALARM_DEFAULT_ENABLED
#define ALARM_DEFAULT_ENABLED 0
#endif
#define ALARM_DEFAULT_HOUR 12
#define ALARM_DEFAULT_MINUTE 31
#define CLOCK_PERIOD_MS 1000
#define SENSOR_PERIOD_MS 5000
#define BUTTON_DEBOUNCE_US 25000
#define BUTTON_HOLD_US 800000
#define US 1000000LL

// Web development: keep protected AP available even after STA connects.
#define WEB_KEEP_AP 1
#define WEB_CONNECT_TIMEOUT_MS 20000
#define WEB_RETRY_MS 15000

// OLED alert refresh; normal pages remain event-driven.
#define ALERT_FRAME_MS 150
