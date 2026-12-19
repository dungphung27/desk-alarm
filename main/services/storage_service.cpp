#include "storage_service.hpp"
#include "storage_record.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_err.h"
#include "nvs.h"
#include "nvs_flash.h"

namespace {
constexpr const char *TAG = "CLOCK_NVS";
constexpr const char *KEY = "state_v1";
QueueHandle_t queue{};
nvs_handle_t handle{};
clock_record_t loaded{}, offered{};
bool ready = false, have_loaded = false, have_offered = false;
}

bool storage_init() {
    // Never erase NVS: Wi-Fi and unrelated configuration share the partition.
    esp_err_t e = nvs_flash_init();
    if (e == ESP_OK) e = nvs_open("clockstate", NVS_READWRITE, &handle);
    if (e != ESP_OK) { ESP_LOGE(TAG, "NVS init: %s", esp_err_to_name(e)); return false; }
    queue = xQueueCreate(1, sizeof(clock_record_t));
    if (!queue) { nvs_close(handle); ESP_LOGE(TAG, "Queue allocation failed"); return false; }
    size_t len = sizeof(loaded);
    e = nvs_get_blob(handle, KEY, &loaded, &len);
    have_loaded = e == ESP_OK && len == sizeof(loaded) && clock_record_valid(loaded);
    if (have_loaded) { offered = loaded; have_offered = true; }
    else if (e != ESP_ERR_NVS_NOT_FOUND) ESP_LOGW(TAG, "Invalid/unreadable record: %s; using defaults", esp_err_to_name(e));
    ready = true;
    return true;
}
void storage_restore(state_t &s) {
    if (ready && have_loaded && clock_record_restore(loaded, s)) {
        ESP_LOGI(TAG, "Restored alarm %02d:%02d %s; focus %d min, left %d s, mode %d",
            s.alarm_h, s.alarm_m, s.enabled ? "ON" : "OFF", s.focus_min, s.remaining, static_cast<int>(s.focus));
    }
}
// Called only by AppTask. Never writes flash or blocks the UI.
void storage_offer(const state_t &s) {
    if (!ready) return;
    auto next = clock_record_from_state(s);
    if (!clock_record_valid(next)) return;
    if (have_offered && !clock_record_due(next, offered)) return;
    if (xQueueOverwrite(queue, &next) == pdTRUE) { offered = next; have_offered = true; }
}
void storage_task(void *) {
    clock_record_t pending{}, last = loaded;
    bool have_last = have_loaded;
    for (;;) {
        if (xQueueReceive(queue, &pending, portMAX_DELAY) != pdTRUE) continue;
        for (;;) {
            // Coalesce fast encoder edits, within a 750 ms batching window.
            vTaskDelay(pdMS_TO_TICKS(750));
            clock_record_t newer{};
            if (xQueueReceive(queue, &newer, 0) == pdTRUE) pending = newer;
            if (have_last && clock_record_equal(pending, last)) break;
            esp_err_t e = nvs_set_blob(handle, KEY, &pending, sizeof(pending));
            if (e == ESP_OK) e = nvs_commit(handle);
            if (e == ESP_OK) {
                last = pending; have_last = true;
                ESP_LOGI(TAG, "Saved alarm %02u:%02u %s; focus %u min, left %u s, mode %u",
                    (unsigned)pending.hour, (unsigned)pending.minute, pending.enabled ? "ON" : "OFF",
                    (unsigned)pending.focus_min, (unsigned)pending.remaining, (unsigned)pending.focus);
                break;
            }
            ESP_LOGE(TAG, "Save failed: %s; retry", esp_err_to_name(e));
            if (xQueueReceive(queue, &newer, pdMS_TO_TICKS(5000)) == pdTRUE) pending = newer;
        }
    }
}
