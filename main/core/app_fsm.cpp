#include "app_fsm.hpp"
#include "app_events.hpp"
#include "storage_service.hpp"
#include "esp_timer.h"
#include "esp_log.h"

static constexpr const char *TAG = "APP_FSM";

static void focus_reset(state_t *s)
{
    s->total = s->focus_min * 60;
    s->remaining = s->total;
    s->focus = FOCUS_READY;
    s->focus_alert = false;
}

// AppTask is the only writer of state. All other tasks exchange messages.
void app_task(void *arg)
{
    (void)arg;
    state_t s{};
    s.tab = TAB_CLOCK;
    s.seconds = CLOCK_START_SECONDS;
    s.clock_valid = !ENABLE_RTC;
    s.alarm_h = ALARM_DEFAULT_HOUR;
    s.alarm_m = ALARM_DEFAULT_MINUTE;
    s.enabled = ALARM_DEFAULT_ENABLED != 0;
    s.focus_min = FOCUS_DEFAULT_MIN;
    focus_reset(&s);
    int64_t origin = esp_timer_get_time();
    int64_t clock_base = CLOCK_START_SECONDS;
    int64_t deadline = 0, paused_us = 0, snooze_at = -1, last_minute = -1;
#if ENABLE_PERSISTENCE
    storage_restore(s);
    if (s.focus == FOCUS_PAUSED) paused_us = static_cast<int64_t>(s.remaining)*US;
    storage_offer(s);
#endif
    unsigned old_flags = 0;
    app_display_publish(&s);
    app_alarm_publish(old_flags);

    for (;;) {
        app_message_t message{};
        if (!app_event_receive(&message)) continue;
        event_t ev = message.event;
        int64_t now = esp_timer_get_time();
        int64_t seconds = clock_base + (now - origin)/US;

#if ENABLE_RTC
        if (ev == EV_RTC) {
            s.rtc_ok = message.c == 1;
            if (s.rtc_ok && message.a >= 0 && message.a < 86400 && message.b >= 0) {
                int64_t sampled = static_cast<int64_t>(message.b)*86400 + message.a;
                // Do not ring immediately after initial synchronization or a large time jump.
                if (!s.clock_valid || sampled-seconds > 5 || seconds-sampled > 5)
                    last_minute = sampled/60;
                clock_base = seconds = sampled; origin = now; s.clock_valid = true;
            }
        }
#endif
        s.seconds = (unsigned)(seconds % 86400);
#if ENABLE_DHT22
        if (ev == EV_SENSOR) {
            sensor_sample_t sample;
            if (app_sensor_receive(&sample)) {
                s.env_ok = sample.ok;
                s.temp10 = sample.temp10;
                s.hum10 = sample.hum10;
            }
        }
#endif
        // Focus timer is monotonic and independent of the selected tab.
        if (s.focus == FOCUS_RUNNING) {
            int64_t left = deadline - now;
            if (left <= 0) {
                s.remaining = 0;
                s.focus = FOCUS_DONE;
                s.focus_alert = true;
            } else {
                s.remaining = (int)((left + US - 1)/US);
            }
        }
        int64_t minute = seconds/60;
        if (s.clock_valid && s.enabled && minute%1440 == s.alarm_h*60 + s.alarm_m && minute != last_minute) {
            last_minute = minute;
            s.ring = true;
            s.snooze = false;
            snooze_at = -1;
        }
        if (snooze_at >= 0 && now >= snooze_at) {
            s.ring = true;
            s.snooze = false;
            snooze_at = -1;
        }

        // Alert handling takes precedence over navigation and editing.
        if (ev == EV_WEB) {
            switch (message.action) {
            case WEB_ALARM_SET:
                if (message.a >= 0 && message.a < 24 && message.b >= 0 && message.b < 60 && (message.c == 0 || message.c == 1)) {
                    s.alarm_h = message.a; s.alarm_m = message.b; s.enabled = message.c != 0;
                    s.edit = 0; s.snooze = false; snooze_at = -1;
                    if (!s.enabled) s.ring = false;
                }
                break;
            case WEB_ALARM_STOP:
                s.ring = false; s.snooze = false; snooze_at = -1; break;
            case WEB_ALARM_SNOOZE:
                if (s.ring) { s.ring = false; s.snooze = true; snooze_at = now + SNOOZE_SECONDS*US; }
                break;
            case WEB_FOCUS_SET:
                if (message.a >= 1 && message.a <= 120 && s.focus != FOCUS_RUNNING && s.focus != FOCUS_PAUSED) {
                    s.focus_min = message.a; focus_reset(&s);
                }
                break;
            case WEB_FOCUS_START:
                if (s.focus == FOCUS_PAUSED) { deadline = now + paused_us; s.focus = FOCUS_RUNNING; }
                else if (s.focus != FOCUS_RUNNING) { focus_reset(&s); deadline = now + (int64_t)s.total*US; s.focus = FOCUS_RUNNING; }
                break;
            case WEB_FOCUS_PAUSE:
                if (s.focus == FOCUS_RUNNING) { paused_us = deadline - now; s.focus = FOCUS_PAUSED; }
                break;
            case WEB_FOCUS_RESET: focus_reset(&s); break;
            case WEB_FOCUS_ACK: s.focus_alert = false; break;
            case WEB_CLOCK_SET:
                if (message.a >= 0 && message.a < 86400) {
                    // Keep day index; shift wall clock only, not monotonic focus/snooze deadlines.
                    clock_base = (seconds/86400)*86400 + message.a;
                    origin = now; s.seconds = static_cast<unsigned>(message.a);
                    last_minute = clock_base/60;
                    s.clock_valid = true;
#if ENABLE_RTC
                    s.rtc_ok = false;
                    app_rtc_request(message.a, message.b);
#endif
                }
                break;
            }
        } else if (s.ring) {
            if (ev == EV_BOOT) {
                s.ring = false;
                s.snooze = true;
                snooze_at = now + SNOOZE_SECONDS*US;
            } else if (ev == EV_PRESS || ev == EV_HOLD) {
                s.ring = false;
                s.snooze = false;
                snooze_at = -1;
            }
        } else if (s.focus_alert) {
            if (ev == EV_PRESS || ev == EV_HOLD || ev == EV_BOOT) {
                s.focus_alert = false;
                s.tab = TAB_FOCUS;
                s.edit = 0;
            }
        } else if (s.edit) {
            if (ev == EV_BOOT || ev == EV_HOLD) {
                s.edit = 0;
            } else if (ev == EV_PRESS) {
                if (s.edit < 3) s.edit++;
                else {
                    s.alarm_h = s.draft_h;
                    s.alarm_m = s.draft_m;
                    s.enabled = s.draft_enabled;
                    s.edit = 0;
                    s.snooze = false;
                    snooze_at = -1;
                    ESP_LOGI(TAG, "Alarm %02d:%02d %s", s.alarm_h, s.alarm_m, s.enabled ? "ON" : "OFF");
                }
            } else if (ev == EV_CW || ev == EV_CCW) {
                int d = ev == EV_CW ? 1 : -1;
                if (s.edit == 1) s.draft_h = (s.draft_h + d + 24)%24;
                else if (s.edit == 2) s.draft_m = (s.draft_m + d + 60)%60;
                else s.draft_enabled = d > 0;
            }
        } else if (ev == EV_BOOT) {
            s.tab = static_cast<tab_t>((s.tab + 1)%TAB_COUNT);
            s.wifi_details = false;
        } else if (s.tab == TAB_WIFI && ev == EV_PRESS) {
            s.wifi_details = !s.wifi_details;
        } else if (s.tab == TAB_CLOCK && ev == EV_PRESS) {
            s.draft_h = s.alarm_h;
            s.draft_m = s.alarm_m;
            s.draft_enabled = s.enabled;
            s.edit = 1;
        } else if (s.tab == TAB_FOCUS) {
            if (ev == EV_HOLD) {
                focus_reset(&s);
            } else if (ev == EV_PRESS) {
                if (s.focus == FOCUS_RUNNING) {
                    paused_us = deadline - now;
                    if (paused_us < 0) paused_us = 0;
                    s.focus = FOCUS_PAUSED;
                } else if (s.focus == FOCUS_PAUSED) {
                    deadline = now + paused_us;
                    s.focus = FOCUS_RUNNING;
                } else {
                    focus_reset(&s);
                    deadline = now + (int64_t)s.total*US;
                    s.focus = FOCUS_RUNNING;
                }
            } else if ((ev == EV_CW || ev == EV_CCW) && (s.focus == FOCUS_READY || s.focus == FOCUS_DONE)) {
                s.focus_min += ev == EV_CW ? 1 : -1;
                if (s.focus_min < 1) s.focus_min = 1;
                if (s.focus_min > 120) s.focus_min = 120;
                focus_reset(&s);
            }
        }
#if ENABLE_PERSISTENCE
        storage_offer(s);
#endif
        unsigned flags = (s.ring ? 1U : 0U) | (s.focus_alert ? 2U : 0U);
        if (flags != old_flags) {
            app_alarm_publish(flags);
            old_flags = flags;
        }
        app_display_publish(&s);
    }
}
