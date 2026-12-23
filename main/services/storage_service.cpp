#include "storage_service.hpp"
#include "storage_record.hpp"
#include "app_config.hpp"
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
constexpr const char *SETTINGS_KEY = "audio_v1";
constexpr const char *TONE_KEY = "tone_v1";
constexpr const char *ALARMS_KEY = "alarms_v1";
struct record_t { clock_record_t clock; settings_record_t settings; uint32_t alarm_hz; alarms_record_t alarms; };
QueueHandle_t queue{};
nvs_handle_t handle{};
record_t loaded{}, offered{};
bool ready = false, have_clock = false, have_settings = false, have_offered = false, have_tone = false, have_alarms=false;
}
bool storage_init() {
    // Keep existing alarm/focus and Wi-Fi credentials. Never erase NVS.
    esp_err_t e = nvs_flash_init();
    if (e == ESP_OK) e = nvs_open("clockstate", NVS_READWRITE, &handle);
    if (e != ESP_OK) { ESP_LOGE(TAG, "NVS init: %s", esp_err_to_name(e)); return false; }
    queue = xQueueCreate(1, sizeof(record_t));
    if (!queue) { nvs_close(handle); return false; }
    size_t len = sizeof(loaded.clock);
    e = nvs_get_blob(handle, KEY, &loaded.clock, &len);
    have_clock = e == ESP_OK && len == sizeof(loaded.clock) && clock_record_valid(loaded.clock);
    len = sizeof(loaded.settings);
    e = nvs_get_blob(handle, SETTINGS_KEY, &loaded.settings, &len);
    have_settings = e == ESP_OK && len == sizeof(loaded.settings) && settings_valid(loaded.settings);
    have_tone = nvs_get_u32(handle,TONE_KEY,&loaded.alarm_hz)==ESP_OK && loaded.alarm_hz>=ALARM_HZ_MIN && loaded.alarm_hz<=ALARM_HZ_MAX;
    len=sizeof(loaded.alarms);
    have_alarms=nvs_get_blob(handle,ALARMS_KEY,&loaded.alarms,&len)==ESP_OK&&len==sizeof(loaded.alarms)&&alarms_record_valid(loaded.alarms);
    ready = true;
    return true;
}
void storage_restore(state_t &s) {
    if (ready && have_clock && clock_record_restore(loaded.clock, s))
        ESP_LOGI(TAG, "Restored alarm and focus; remaining=%d", s.remaining);
    if(ready&&have_alarms)alarms_record_restore(loaded.alarms,s);
    if (ready && have_tone) s.alarm_hz=loaded.alarm_hz;
    if (ready && have_settings && settings_restore(loaded.settings, s))
        ESP_LOGI(TAG, "Restored effects=%d alarm=%d reversed=%d", s.ui_volume, s.alarm_volume, s.encoder_reversed);
}
void storage_offer(const state_t &s) {
    if (!ready) return;
    record_t next{clock_record_from_state(s), settings_from_state(s),static_cast<uint32_t>(s.alarm_hz),alarms_record_from_state(s)};
    if (!clock_record_valid(next.clock) || !settings_valid(next.settings) || !alarms_record_valid(next.alarms) || next.alarm_hz<ALARM_HZ_MIN || next.alarm_hz>ALARM_HZ_MAX) return;
    if (have_offered && !clock_record_due(next.clock, offered.clock) &&
        settings_equal(next.settings, offered.settings) && next.alarm_hz==offered.alarm_hz && alarms_record_equal(next.alarms,offered.alarms)) return;
    // Sound edits must not postpone the independent focus checkpoint.
    if (have_offered && !clock_record_due(next.clock, offered.clock)) next.clock = offered.clock;
    if (xQueueOverwrite(queue, &next) == pdTRUE) { offered=next; have_offered=true; }
}
void storage_task(void *) {
    record_t pending{}, last=loaded;
    bool valid_clock=have_clock, valid_settings=have_settings, valid_tone=have_tone, valid_alarms=have_alarms;
    for (;;) {
        if (xQueueReceive(queue, &pending, portMAX_DELAY) != pdTRUE) continue;
        for (;;) {
            vTaskDelay(pdMS_TO_TICKS(750)); // batch encoder edits
            record_t newer{};
            if (xQueueReceive(queue, &newer, 0) == pdTRUE) pending=newer;
            bool write_clock=!valid_clock || !clock_record_equal(pending.clock,last.clock);
            bool write_settings=!valid_settings || !settings_equal(pending.settings,last.settings);
            bool write_tone=!valid_tone || pending.alarm_hz!=last.alarm_hz;
            bool write_alarms=!valid_alarms||!alarms_record_equal(pending.alarms,last.alarms);
            if (!write_clock && !write_settings && !write_tone && !write_alarms) break;
            esp_err_t e=ESP_OK;
            if (write_clock) e=nvs_set_blob(handle,KEY,&pending.clock,sizeof(pending.clock));
            if (e==ESP_OK && write_settings) e=nvs_set_blob(handle,SETTINGS_KEY,&pending.settings,sizeof(pending.settings));
            if (e==ESP_OK && write_tone) e=nvs_set_u32(handle,TONE_KEY,pending.alarm_hz);
            if(e==ESP_OK&&write_alarms)e=nvs_set_blob(handle,ALARMS_KEY,&pending.alarms,sizeof pending.alarms);
            if (e==ESP_OK) e=nvs_commit(handle);
            if (e==ESP_OK) {
                last=pending; valid_clock=valid_settings=valid_tone=valid_alarms=true;
                ESP_LOGI(TAG,"Saved clock/settings: effects=%u alarm=%u reversed=%u",
                         (unsigned)pending.settings.ui_volume,(unsigned)pending.settings.alarm_volume,(unsigned)pending.settings.reversed);
                break;
            }
            ESP_LOGE(TAG,"Save failed: %s; retry",esp_err_to_name(e));
            if (xQueueReceive(queue,&newer,pdMS_TO_TICKS(5000))==pdTRUE) pending=newer;
        }
    }
}
