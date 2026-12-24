#include "app_config.hpp"
#include "app_events.hpp"
#include "app_fsm.hpp"
#include "i2c_bus.hpp"
#include "oled.hpp"
#include "input_gpio.hpp"
#include "ds3231.hpp"
#include "buzzer.hpp"
#include "tasks.hpp"
#include "wifi_service.hpp"
#include "storage_service.hpp"
#include "ota_service.hpp"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_log.h"

static constexpr const char *TAG = "CLOCK_V64";

static void start_task(TaskFunction_t fn, const char *name, unsigned stack, UBaseType_t priority)
{
    BaseType_t result = xTaskCreate(fn, name, stack, nullptr, priority, nullptr);
    if (result != pdPASS) {
        ESP_ERROR_CHECK(ESP_ERR_NO_MEM);
    }
}

extern "C" void app_main(void)
{
    const bool ota_ok = ota_init();
    i2c_master_bus_handle_t bus = clock_i2c_bus_init();
    if (!oled_init(bus)) {
        ota_finish_boot(false);
        return;
    }

    // Allocate all shared queues before any task or encoder interrupt uses them.
    if (!app_events_init()) {
        ESP_LOGE(TAG, "Queue allocation failed");
        ota_finish_boot(false);
        return;
    }
    if (!input_gpio_init()) {
        ESP_LOGE(TAG, "Input queue allocation failed");
        ota_finish_boot(false);
        return;
    }

#if ENABLE_RTC
    rtc_attach(bus);
#endif
    buzzer_init();
#if ENABLE_PERSISTENCE
    const bool storage_ok = storage_init();
    if (storage_ok) {
        start_task(storage_task, "StorageTask", 3072, 2);
    }
#else
    const bool storage_ok = true;
#endif
    const bool net_ok = network_prepare();
    start_task(display_task, "DisplayTask", 4096, 3);
    start_task(alarm_task,   "AlarmTask",   3072, 4);
    start_task(app_task,     "AppTask",     4096, 5);
    start_task(input_task,   "InputTask",   3072, 6);
    start_task(clock_task,   "RTCTask",     4096, 4);
#if ENABLE_DHT22
    start_task(sensor_task,  "SensorTask",  3072, 4);
#endif
    if (net_ok) {
        start_task(network_task, "NetworkTask", 6144, 3);
    }
    ESP_LOGI(TAG, "V6.4 IRQ-driven input with OTA");
    // Confirm only after core state, OLED initialization, storage and local
    // web server are available. A reset before confirmation also triggers rollback.
    if (ota_pending_boot()) {
        bool healthy = false;
        for (int i = 0; i < 100 && ota_ok && storage_ok && net_ok; i++) {
            state_t state{};
            network_state_t net{};
            if (app_state_snapshot(&state) && network_snapshot(&net) && net.web_ready) {
                vTaskDelay(pdMS_TO_TICKS(2000));
                healthy = app_state_snapshot(&state) && network_snapshot(&net) && net.web_ready;
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(200));
        }
        ota_finish_boot(healthy);
    }
}
