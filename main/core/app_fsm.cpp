#include "app_fsm.hpp"
#include "calendar.hpp"
#include "alarm_schedule.hpp"
#include "ota_gate.hpp"
#include "app_events.hpp"
#include "storage_service.hpp"
#include "esp_timer.h"
#include "esp_log.h"
#include <algorithm>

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
    s.alarms[0] = {ALARM_DEFAULT_HOUR,ALARM_DEFAULT_MINUTE,ALARM_DEFAULT_ENABLED!=0,true};
    s.focus_min = FOCUS_DEFAULT_MIN;
    focus_reset(&s);
    s.ui_volume = UI_VOLUME_DEFAULT;
    s.alarm_volume = ALARM_VOLUME_DEFAULT;
    s.alarm_hz = ALARM_HZ_DEFAULT;
    s.encoder_reversed = ENCODER_REVERSED_DEFAULT != 0;
    int64_t origin = esp_timer_get_time();
    int64_t clock_base = CLOCK_START_SECONDS;
    bool calendar_known = false;
    int displayed_day = -1;
    int64_t deadline = 0, paused_us = 0;
    AlarmSchedule alarms;
#if ENABLE_PERSISTENCE
    storage_restore(s);
    if (s.focus == FOCUS_PAUSED) paused_us = static_cast<int64_t>(s.remaining)*US;
    storage_offer(s);
#endif
    audio_state_t audio{0, s.ui_volume, s.alarm_volume, 0, SOUND_NONE, s.alarm_hz};
    app_display_publish(&s);
    app_alarm_publish(audio);

    for (;;) {
        app_message_t message{};
        if (!app_event_receive(&message)) continue;
        event_t ev = message.event;
        if (s.encoder_reversed) {
            if (ev == EV_CW) ev = EV_CCW;
            else if (ev == EV_CCW) ev = EV_CW;
        }
        feedback_t feedback = SOUND_NONE;
        int64_t now = esp_timer_get_time();
        int64_t seconds = clock_base + (now - origin)/US;

#if ENABLE_RTC
        if (ev == EV_RTC) {
            s.rtc_ok = message.c == 1;
            if (s.rtc_ok && message.a >= 0 && message.a < 86400 && message.b >= 0 && message.b < calendar::day_count) {
                int64_t sampled = static_cast<int64_t>(message.b)*86400 + message.a;
                // Do not ring immediately after initial synchronization or a large time jump.
                if (!s.clock_valid || sampled-seconds > 5 || seconds-sampled > 5)
                    alarms.sync(sampled/60);
                clock_base = seconds = sampled; origin = now; s.clock_valid = true;
                calendar_known = true;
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
        alarms.tick(s,seconds,now);

        // Do not begin or edit another session while a firmware write is active.
        if ((ev==EV_CW || ev==EV_CCW || ev==EV_CLICK || ev==EV_PRESS || ev==EV_BOOT || ev==EV_HOLD || ev==EV_WEB)
            && !s.ring && !s.focus_alert && ota_window().busy) ev=EV_TICK;
        // Sound only once per valid detent or debounced button-down.
        // Acknowledging an alert never adds a UI chirp.
        if (!s.ring && !s.focus_alert) {
            if (ev == EV_CW || ev == EV_CCW) feedback = SOUND_TURN;
            else if (ev == EV_CLICK || ev == EV_BOOT) feedback = SOUND_PRESS;
        }
        // Alert handling takes precedence over navigation and editing.
        if (ev == EV_WEB) {
            switch (message.action) {
            case WEB_ALARM_SET: // backward-compatible slot 1
                if (message.a>=0&&message.a<24&&message.b>=0&&message.b<60&&(message.c==0||message.c==1)) {
                    s.alarms[0]={message.a,message.b,message.c!=0,true};alarms.cancel(s,0);
                    if(s.alarm_selected==0)s.edit=0;
                }
                break;
            case WEB_ALARM_SLOT_SET:
                if(valid_alarm_slot(message.a)&&message.b>=0&&message.b<24&&message.c>=0&&message.c<60&&(message.d==0||message.d==1)){
                    s.alarms[message.a]={message.b,message.c,message.d!=0,true};alarms.cancel(s,message.a);
                    if(s.alarm_selected==message.a)s.edit=0;
                }
                break;
            case WEB_ALARM_SLOT_TOGGLE:
                if(valid_alarm_slot(message.a)&&s.alarms[message.a].present&&(message.b==0||message.b==1)){
                    s.alarms[message.a].enabled=message.b!=0;
                    if(!s.alarms[message.a].enabled)alarms.cancel(s,message.a);
                    if(s.alarm_selected==message.a)s.edit=0;
                }
                break;
            case WEB_ALARM_SLOT_DELETE:
                if(valid_alarm_slot(message.a)){
                    s.alarms[message.a]={};alarms.cancel(s,message.a);
                    if(s.alarm_selected==message.a)s.edit=0;
                }
                break;
            case WEB_ALARM_STOP:
                alarms.stop_all(s);break;
            case WEB_ALARM_SNOOZE:
                if(s.ring)alarms.snooze_ringing(s,now+SNOOZE_SECONDS*US);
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
            case WEB_SETTINGS_SET:
                if (message.a >= 0 && message.a <= 100 && message.b >= 0 && message.b <= 100 &&
                    (message.c == 0 || message.c == 1)) {
                    s.ui_volume = message.a; s.alarm_volume = message.b;
                    s.encoder_reversed = message.c != 0;
                }
                break;
            case WEB_ALARM_HZ_SET:
                if (message.a >= ALARM_HZ_MIN && message.a <= ALARM_HZ_MAX) s.alarm_hz = message.a;
                break;
            case WEB_SOUND_TEST:
                if (!s.ring && !s.focus_alert)
                    feedback = message.a == 1 ? SOUND_ALARM_TEST : SOUND_PRESS;
                break;
            case WEB_CLOCK_SET: {
                const int day = calendar::day_index(message.b);
                if (message.a >= 0 && message.a < 86400 && day >= 0) {
                    // Update wall calendar and time without touching monotonic deadlines.
                    clock_base = static_cast<int64_t>(day)*86400 + message.a;
                    calendar_known = true;
                    origin = now; s.seconds = static_cast<unsigned>(message.a);
                    alarms.sync(clock_base/60);
                    s.clock_valid = true;
#if ENABLE_RTC
                    s.rtc_ok = false;
                    app_rtc_request(message.a, message.b);
#endif
                }
                break;
            }
            }
        } else if (s.ring) {
            if(ev==EV_BOOT)alarms.snooze_ringing(s,now+SNOOZE_SECONDS*US);
            else if(ev==EV_PRESS||ev==EV_HOLD)alarms.stop_all(s);
        } else if (s.focus_alert) {
            if (ev == EV_PRESS || ev == EV_HOLD || ev == EV_BOOT) {
                s.focus_alert = false;
                s.tab = TAB_FOCUS;
                s.edit = 0; s.settings_edit = false;
            }
        } else if (s.edit) {
            if (ev == EV_BOOT || ev == EV_HOLD) {
                s.edit = 0;
            } else if (ev == EV_PRESS) {
                if (s.edit < 3) s.edit++;
                else {
                    s.alarms[s.alarm_selected]={s.draft_h,s.draft_m,s.draft_enabled,true};
                    alarms.cancel(s,s.alarm_selected);
                    s.edit=0;
                    ESP_LOGI(TAG,"Alarm %d %02d:%02d %s",s.alarm_selected+1,s.draft_h,s.draft_m,s.draft_enabled?"ON":"OFF");
                }
            } else if (ev == EV_CW || ev == EV_CCW) {
                int d = ev == EV_CW ? 1 : -1;
                if (s.edit == 1) s.draft_h = (s.draft_h + d + 24)%24;
                else if (s.edit == 2) s.draft_m = (s.draft_m + d + 60)%60;
                else s.draft_enabled = d > 0;
            }
        } else if (s.tab == TAB_SETTINGS && ev != EV_BOOT) {
            if (ev == EV_HOLD) s.settings_edit = false;
            else if (ev == EV_PRESS) {
                if (s.settings_item == 2) s.encoder_reversed = !s.encoder_reversed;
                else if (s.settings_item == 4) {
                    // Physical button is mandatory to unlock firmware updates.
                    if (s.focus != FOCUS_RUNNING && !s.ring && !s.focus_alert) ota_toggle_unlock();
                }
                else s.settings_edit = !s.settings_edit;
            } else if (ev == EV_CW || ev == EV_CCW) {
                const int d = ev == EV_CW ? 1 : -1;
                if (!s.settings_edit) s.settings_item = (s.settings_item + d + 5)%5;
                else if (s.settings_item == 0) s.ui_volume = std::clamp(s.ui_volume + d*5, 0, 100);
                else if (s.settings_item == 1) {
                    s.alarm_volume = std::clamp(s.alarm_volume + d*5, 0, 100);
                    feedback = SOUND_ALARM_TEST;
                } else if (s.settings_item == 3) {
                    s.alarm_hz = std::clamp(s.alarm_hz+d*100, ALARM_HZ_MIN, ALARM_HZ_MAX);
                    feedback = SOUND_ALARM_TEST;
                }
            }
        } else if (ev == EV_BOOT) {
            s.settings_edit = false;
            s.tab = static_cast<tab_t>((s.tab + 1)%TAB_COUNT);
            s.wifi_details = false;
        } else if (s.tab == TAB_WIFI && ev == EV_PRESS) {
            s.wifi_details = !s.wifi_details;
        } else if (s.tab == TAB_CLOCK && ev == EV_PRESS) {
            s.tab=TAB_ALARM; // shortcut to dedicated alarm list
        } else if (s.tab == TAB_ALARM) {
            auto &a=s.alarms[s.alarm_selected];
            if(ev==EV_CW||ev==EV_CCW)
                s.alarm_selected=(s.alarm_selected+(ev==EV_CW?1:-1)+ALARM_SLOTS)%ALARM_SLOTS;
            else if(ev==EV_HOLD||(ev==EV_PRESS&&!a.present)){
                s.draft_h=a.present?a.hour:7;s.draft_m=a.present?a.minute:0;
                s.draft_enabled=a.present?a.enabled:true;s.edit=1;
            } else if(ev==EV_PRESS&&a.present){
                a.enabled=!a.enabled;if(!a.enabled)alarms.cancel(s,s.alarm_selected);
            }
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
        if (calendar_known) {
            const int day = static_cast<int>((clock_base+(now-origin)/US)/86400);
            if (day != displayed_day) {
                s.date = calendar::date_from_day(day);
                displayed_day = day;
            }
        }
#if ENABLE_PERSISTENCE
        storage_offer(s);
#endif
        unsigned flags = (s.ring ? 1U : 0U) | (s.focus_alert ? 2U : 0U);
        if (flags) feedback = SOUND_NONE;
        if (flags != audio.flags || s.ui_volume != audio.ui_volume ||
            s.alarm_volume != audio.alarm_volume || s.alarm_hz != audio.alarm_hz || feedback != SOUND_NONE) {
            audio.flags = flags; audio.ui_volume = s.ui_volume;
            audio.alarm_volume = s.alarm_volume; audio.alarm_hz = s.alarm_hz;
            if (feedback != SOUND_NONE) {
                ++audio.feedback_id;
                audio.feedback = feedback;
            }
            app_alarm_publish(audio);
        }
        app_display_publish(&s);
    }
}
