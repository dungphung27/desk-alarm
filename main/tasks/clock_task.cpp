#include "tasks.hpp"
#include "app_events.hpp"
#include "freertos/task.h"
#include "esp_log.h"
#include "ds3231.hpp"

#if ENABLE_RTC
static TaskHandle_t rtc_task_handle = nullptr;

static void sqw_isr(void *)
{
    BaseType_t wake = pdFALSE;
    vTaskNotifyGiveFromISR(rtc_task_handle, &wake);
    if (wake == pdTRUE) {
        portYIELD_FROM_ISR();
    }
}

static bool rtc_interrupt_init(void)
{
    rtc_task_handle = xTaskGetCurrentTaskHandle();

    gpio_config_t config = {};
    config.pin_bit_mask = 1ULL << RTC_SQW;
    config.mode = GPIO_MODE_INPUT;
    config.pull_up_en = GPIO_PULLUP_ENABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;

    // Input GPIO driver da cai ISR service, RTCTask chi dang ky chan SQW.
    if (gpio_config(&config) != ESP_OK) return false;
    if (gpio_set_intr_type(RTC_SQW, GPIO_INTR_NEGEDGE) != ESP_OK) return false;
    if (gpio_isr_handler_add(RTC_SQW, sqw_isr, nullptr) != ESP_OK) return false;

    return true;
}
#endif

void clock_task(void *)
{
#if ENABLE_RTC
    bool irq_ok = rtc_interrupt_init();
    bool configured = false;
    int previous_valid = -2;
    int previous_irq = -1;

    for (;;) {
        // Neu co yeu cau dong bo gio tu Web, ghi vao DS3231.
        rtc_set_t request = {};
        if (app_rtc_take(&request)) {
            configured = rtc_set(request.seconds, request.date);
            ESP_LOGI("RTC", "Web time write: %s", configured ? "OK" : "FAILED");
        }

        if (!configured) {
            configured = rtc_configure();
        }

        // Doc va gui thoi gian ve AppTask.
        int seconds = 0;
        int day = 0;
        int valid = rtc_read(seconds, day);

        if (valid < 0) {
            configured = false;
        }
        if (valid != previous_valid) {
            if (valid == 1) {
                ESP_LOGI("RTC", "DS3231 valid");
            } else if (valid == 0) {
                ESP_LOGI("RTC", "Set date/time from Web (OSF or invalid)");
            } else {
                ESP_LOGI("RTC", "I2C error");
            }
            previous_valid = valid;
        }

        app_rtc_publish(seconds, day, valid);

        // Cho xung SQW. Timeout chi la du phong khi mat xung RTC.
        bool pulse = false;
        if (irq_ok) {
            pulse = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1250)) > 0;
        } else {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }

        if (static_cast<int>(pulse) != previous_irq) {
            if (pulse) {
                ESP_LOGI("RTC", "SQW interrupt");
            } else {
                ESP_LOGI("RTC", "SQW timeout; polling");
            }
            previous_irq = static_cast<int>(pulse);
        }
    }
#else
    TickType_t last_wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(CLOCK_PERIOD_MS));
        app_event_send(EV_TICK);
    }
#endif
}
