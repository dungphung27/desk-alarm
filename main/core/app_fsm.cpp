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

// Chi AppTask so huu va thay doi cac bien nay.
// Focus va snooze su dung dong ho monotonic, khong phu thuoc gio lich.
struct app_runtime_t {
    state_t state = {};
    AlarmSchedule alarms;
    int64_t origin = 0;
    int64_t clock_base = CLOCK_START_SECONDS;
    int64_t focus_deadline = 0;
    int64_t paused_us = 0;
    bool calendar_known = false;
    int displayed_day = -1;
    audio_state_t audio = {};
};

static void focus_reset(state_t *state)
{
    state->total = state->focus_min * 60;
    state->remaining = state->total;
    state->focus = FOCUS_READY;
    state->focus_alert = false;
}

static void initialize_app(app_runtime_t &app)
{
    state_t &state = app.state;
    state.tab = TAB_CLOCK;
    state.seconds = CLOCK_START_SECONDS;
    state.clock_valid = (ENABLE_RTC == 0);
    state.alarms[0] = {ALARM_DEFAULT_HOUR, ALARM_DEFAULT_MINUTE,
                       ALARM_DEFAULT_ENABLED != 0, true};
    state.focus_min = FOCUS_DEFAULT_MIN;
    focus_reset(&state);

    state.ui_volume = UI_VOLUME_DEFAULT;
    state.alarm_volume = ALARM_VOLUME_DEFAULT;
    state.alarm_hz = ALARM_HZ_DEFAULT;
    state.encoder_reversed = (ENCODER_REVERSED_DEFAULT != 0);
    app.origin = esp_timer_get_time();

#if ENABLE_PERSISTENCE
    storage_restore(state);
    if (state.focus == FOCUS_PAUSED) {
        app.paused_us = static_cast<int64_t>(state.remaining) * US;
    }
    storage_offer(state);
#endif

    app.audio.flags = 0;
    app.audio.ui_volume = state.ui_volume;
    app.audio.alarm_volume = state.alarm_volume;
    app.audio.feedback_id = 0;
    app.audio.feedback = SOUND_NONE;
    app.audio.alarm_hz = state.alarm_hz;

    app_display_publish(&state);
    app_alarm_publish(app.audio);
}

static event_t input_direction(event_t event, bool reversed)
{
    if (reversed) {
        if (event == EV_CW) return EV_CCW;
        if (event == EV_CCW) return EV_CW;
    }
    return event;
}

static bool is_rotation(event_t event)
{
    return event == EV_CW || event == EV_CCW;
}

static int rotation_direction(event_t event)
{
    if (event == EV_CW) {
        return 1;
    }
    return -1;
}

static bool is_user_event(event_t event)
{
    return is_rotation(event) || event == EV_CLICK ||
           event == EV_PRESS || event == EV_BOOT ||
           event == EV_HOLD || event == EV_WEB;
}

static int64_t update_clock(app_runtime_t &app,
                            const app_message_t &message, int64_t now)
{
    state_t &state = app.state;
    int64_t seconds = app.clock_base + (now - app.origin) / US;

#if ENABLE_RTC
    if (message.event == EV_RTC) {
        state.rtc_ok = (message.c == 1);
        bool valid_time = message.a >= 0 && message.a < 86400;
        bool valid_day = message.b >= 0 && message.b < calendar::day_count;

        if (state.rtc_ok && valid_time && valid_day) {
            int64_t sampled = static_cast<int64_t>(message.b) * 86400 + message.a;
            // Khoi dong / chinh gio lon: khong bao thuc gia ngay luc dong bo.
            if (!state.clock_valid || sampled - seconds > 5 || seconds - sampled > 5) {
                app.alarms.sync(sampled / 60);
            }
            app.clock_base = sampled;
            seconds = sampled;
            app.origin = now;
            state.clock_valid = true;
            app.calendar_known = true;
        }
    }
#endif

    state.seconds = static_cast<unsigned>(seconds % 86400);
    return seconds;
}

static void update_sensor(state_t &state, event_t event)
{
#if ENABLE_DHT22
    if (event == EV_SENSOR) {
        sensor_sample_t sample = {};
        if (app_sensor_receive(&sample)) {
            state.env_ok = sample.ok;
            state.temp10 = sample.temp10;
            state.hum10 = sample.hum10;
        }
    }
#else
    (void)state;
    (void)event;
#endif
}

static void update_focus(app_runtime_t &app, int64_t now)
{
    state_t &state = app.state;
    if (state.focus != FOCUS_RUNNING) {
        return;
    }

    int64_t left = app.focus_deadline - now;
    if (left <= 0) {
        state.remaining = 0;
        state.focus = FOCUS_DONE;
        state.focus_alert = true;
    } else {
        state.remaining = static_cast<int>((left + US - 1) / US);
    }
}

static void focus_start(app_runtime_t &app, int64_t now)
{
    state_t &state = app.state;

    if (state.focus == FOCUS_PAUSED) {
        app.focus_deadline = now + app.paused_us;
        state.focus = FOCUS_RUNNING;
    } else if (state.focus != FOCUS_RUNNING) {
        focus_reset(&state);
        app.focus_deadline = now + static_cast<int64_t>(state.total) * US;
        state.focus = FOCUS_RUNNING;
    }
}

static void focus_pause(app_runtime_t &app, int64_t now)
{
    if (app.state.focus == FOCUS_RUNNING) {
        app.paused_us = app.focus_deadline - now;
        app.state.focus = FOCUS_PAUSED;
    }
}

static bool valid_alarm_time(int hour, int minute, int enabled)
{
    return hour >= 0 && hour < 24 &&
           minute >= 0 && minute < 60 &&
           (enabled == 0 || enabled == 1);
}

static void set_alarm(app_runtime_t &app, int slot, int hour,
                      int minute, int enabled)
{
    if (!valid_alarm_slot(slot) || !valid_alarm_time(hour, minute, enabled)) {
        return;
    }

    state_t &state = app.state;
    state.alarms[slot] = {hour, minute, enabled != 0, true};
    app.alarms.cancel(state, slot);

    if (state.alarm_selected == slot) {
        state.edit = 0;
    }
}

static void toggle_alarm(app_runtime_t &app, int slot, int enabled)
{
    state_t &state = app.state;
    if (!valid_alarm_slot(slot) || !state.alarms[slot].present) {
        return;
    }
    if (enabled != 0 && enabled != 1) {
        return;
    }

    state.alarms[slot].enabled = (enabled != 0);
    if (!state.alarms[slot].enabled) {
        app.alarms.cancel(state, slot);
    }
    if (state.alarm_selected == slot) {
        state.edit = 0;
    }
}

static void delete_alarm(app_runtime_t &app, int slot)
{
    if (!valid_alarm_slot(slot)) {
        return;
    }

    state_t &state = app.state;
    state.alarms[slot] = {};
    app.alarms.cancel(state, slot);
    if (state.alarm_selected == slot) {
        state.edit = 0;
    }
}

static void set_clock_from_web(app_runtime_t &app,
                               int seconds, int date, int64_t now)
{
    const int day = calendar::day_index(date);
    if (seconds < 0 || seconds >= 86400 || day < 0) {
        return;
    }

    // Dong bo gio lich, giu nguyen deadline monotonic cua Focus.
    app.clock_base = static_cast<int64_t>(day) * 86400 + seconds;
    app.calendar_known = true;
    app.origin = now;
    app.state.seconds = static_cast<unsigned>(seconds);
    app.alarms.sync(app.clock_base / 60);
    app.state.clock_valid = true;
#if ENABLE_RTC
    app.state.rtc_ok = false;
    app_rtc_request(seconds, date);
#endif
}

static void handle_web_command(app_runtime_t &app, const app_message_t &message,
                               int64_t now, feedback_t &feedback)
{
    state_t &state = app.state;

    switch (message.action) {
    case WEB_ALARM_SET:
        set_alarm(app, 0, message.a, message.b, message.c);
        break;

    case WEB_ALARM_SLOT_SET:
        set_alarm(app, message.a, message.b, message.c, message.d);
        break;

    case WEB_ALARM_SLOT_TOGGLE:
        toggle_alarm(app, message.a, message.b);
        break;

    case WEB_ALARM_SLOT_DELETE:
        delete_alarm(app, message.a);
        break;

    case WEB_ALARM_STOP:
        app.alarms.stop_all(state);
        break;

    case WEB_ALARM_SNOOZE:
        if (state.ring) {
            app.alarms.snooze_ringing(state, now + SNOOZE_SECONDS * US);
        }
        break;

    case WEB_FOCUS_SET:
        if (message.a >= 1 && message.a <= 120 &&
            state.focus != FOCUS_RUNNING && state.focus != FOCUS_PAUSED) {
            state.focus_min = message.a;
            focus_reset(&state);
        }
        break;

    case WEB_FOCUS_START:
        focus_start(app, now);
        break;

    case WEB_FOCUS_PAUSE:
        focus_pause(app, now);
        break;

    case WEB_FOCUS_RESET:
        focus_reset(&state);
        break;

    case WEB_FOCUS_ACK:
        state.focus_alert = false;
        break;

    case WEB_SETTINGS_SET:
        if (message.a >= 0 && message.a <= 100 &&
            message.b >= 0 && message.b <= 100 &&
            (message.c == 0 || message.c == 1)) {
            state.ui_volume = message.a;
            state.alarm_volume = message.b;
            state.encoder_reversed = (message.c != 0);
        }
        break;

    case WEB_ALARM_HZ_SET:
        if (message.a >= ALARM_HZ_MIN && message.a <= ALARM_HZ_MAX) {
            state.alarm_hz = message.a;
        }
        break;

    case WEB_SOUND_TEST:
        if (!state.ring && !state.focus_alert) {
            if (message.a == 1) {
                feedback = SOUND_ALARM_TEST;
            } else {
                feedback = SOUND_PRESS;
            }
        }
        break;

    case WEB_CLOCK_SET:
        set_clock_from_web(app, message.a, message.b, now);
        break;
    }
}

static void handle_alarm_edit(app_runtime_t &app, event_t event)
{
    state_t &state = app.state;

    if (event == EV_BOOT || event == EV_HOLD) {
        state.edit = 0;
    } else if (event == EV_PRESS) {
        if (state.edit < 3) {
            state.edit++;
        } else {
            state.alarms[state.alarm_selected] = {
                state.draft_h, state.draft_m, state.draft_enabled, true
            };
            app.alarms.cancel(state, state.alarm_selected);
            state.edit = 0;
            ESP_LOGI(TAG, "Alarm %d %02d:%02d %s",
                     state.alarm_selected + 1, state.draft_h, state.draft_m,
                     state.draft_enabled ? "ON" : "OFF");
        }
    } else if (is_rotation(event)) {
        int direction = rotation_direction(event);

        if (state.edit == 1) {
            state.draft_h = (state.draft_h + direction + 24) % 24;
        } else if (state.edit == 2) {
            state.draft_m = (state.draft_m + direction + 60) % 60;
        } else {
            state.draft_enabled = (direction > 0);
        }
    }
}

static void handle_settings(state_t &state, event_t event, feedback_t &feedback)
{
    if (event == EV_HOLD) {
        state.settings_edit = false;
    } else if (event == EV_PRESS) {
        if (state.settings_item == 2) {
            state.encoder_reversed = !state.encoder_reversed;
        } else if (state.settings_item == 4) {
            // OTA chi mo khoa tu thao tac truc tiep tren dong ho.
            if (state.focus != FOCUS_RUNNING && !state.ring && !state.focus_alert) {
                ota_toggle_unlock();
            }
        } else {
            state.settings_edit = !state.settings_edit;
        }
    } else if (is_rotation(event)) {
        int direction = rotation_direction(event);

        if (!state.settings_edit) {
            state.settings_item = (state.settings_item + direction + 5) % 5;
        } else if (state.settings_item == 0) {
            state.ui_volume = std::clamp(state.ui_volume + direction * 5, 0, 100);
        } else if (state.settings_item == 1) {
            state.alarm_volume = std::clamp(state.alarm_volume + direction * 5, 0, 100);
            feedback = SOUND_ALARM_TEST;
        } else if (state.settings_item == 3) {
            state.alarm_hz = std::clamp(state.alarm_hz + direction * 100,
                                        ALARM_HZ_MIN, ALARM_HZ_MAX);
            feedback = SOUND_ALARM_TEST;
        }
    }
}

static void handle_alarm_list(app_runtime_t &app, event_t event)
{
    state_t &state = app.state;
    alarm_slot_t &alarm = state.alarms[state.alarm_selected];

    if (is_rotation(event)) {
        int direction = rotation_direction(event);
        state.alarm_selected = (state.alarm_selected + direction + ALARM_SLOTS) % ALARM_SLOTS;
    } else if (event == EV_HOLD || (event == EV_PRESS && !alarm.present)) {
        if (alarm.present) {
            state.draft_h = alarm.hour;
            state.draft_m = alarm.minute;
            state.draft_enabled = alarm.enabled;
        } else {
            state.draft_h = 7;
            state.draft_m = 0;
            state.draft_enabled = true;
        }
        state.edit = 1;
    } else if (event == EV_PRESS && alarm.present) {
        alarm.enabled = !alarm.enabled;
        if (!alarm.enabled) {
            app.alarms.cancel(state, state.alarm_selected);
        }
    }
}

static void handle_focus_tab(app_runtime_t &app, event_t event, int64_t now)
{
    state_t &state = app.state;

    if (event == EV_HOLD) {
        focus_reset(&state);
    } else if (event == EV_PRESS) {
        if (state.focus == FOCUS_RUNNING) {
            focus_pause(app, now);
            if (app.paused_us < 0) {
                app.paused_us = 0;
            }
        } else {
            focus_start(app, now);
        }
    } else if (is_rotation(event) &&
               (state.focus == FOCUS_READY || state.focus == FOCUS_DONE)) {
        state.focus_min += rotation_direction(event);
        if (state.focus_min < 1) state.focus_min = 1;
        if (state.focus_min > 120) state.focus_min = 120;
        focus_reset(&state);
    }
}

// Priority logic: bao thuc -> focus alert -> chinh sua -> dieu huong tab.
static void handle_local_event(app_runtime_t &app, event_t event,
                               int64_t now, feedback_t &feedback)
{
    state_t &state = app.state;

    if (state.ring) {
        if (event == EV_BOOT) {
            app.alarms.snooze_ringing(state, now + SNOOZE_SECONDS * US);
        } else if (event == EV_PRESS || event == EV_HOLD) {
            app.alarms.stop_all(state);
        }
        return;
    }

    if (state.focus_alert) {
        if (event == EV_PRESS || event == EV_HOLD || event == EV_BOOT) {
            state.focus_alert = false;
            state.tab = TAB_FOCUS;
            state.edit = 0;
            state.settings_edit = false;
        }
        return;
    }

    if (state.edit != 0) {
        handle_alarm_edit(app, event);
        return;
    }

    if (state.tab == TAB_SETTINGS && event != EV_BOOT) {
        handle_settings(state, event, feedback);
        return;
    }

    if (event == EV_BOOT) {
        state.settings_edit = false;
        state.tab = static_cast<tab_t>((state.tab + 1) % TAB_COUNT);
        state.wifi_details = false;
    } else if (state.tab == TAB_WIFI && event == EV_PRESS) {
        state.wifi_details = !state.wifi_details;
    } else if (state.tab == TAB_CLOCK && event == EV_PRESS) {
        state.tab = TAB_ALARM;
    } else if (state.tab == TAB_ALARM) {
        handle_alarm_list(app, event);
    } else if (state.tab == TAB_FOCUS) {
        handle_focus_tab(app, event, now);
    }
}

static feedback_t get_feedback(const state_t &state, event_t event)
{
    if (state.ring || state.focus_alert) {
        return SOUND_NONE;
    }
    if (is_rotation(event)) {
        return SOUND_TURN;
    }
    if (event == EV_CLICK || event == EV_BOOT) {
        return SOUND_PRESS;
    }
    return SOUND_NONE;
}

static void update_date(app_runtime_t &app, int64_t now)
{
    if (!app.calendar_known) {
        return;
    }

    const int day = static_cast<int>((app.clock_base + (now - app.origin) / US) / 86400);
    if (day != app.displayed_day) {
        app.state.date = calendar::date_from_day(day);
        app.displayed_day = day;
    }
}

static void publish_state(app_runtime_t &app, feedback_t feedback)
{
    state_t &state = app.state;
    audio_state_t &audio = app.audio;

#if ENABLE_PERSISTENCE
    storage_offer(state);
#endif

    unsigned flags = 0;
    if (state.ring) flags |= 1U;
    if (state.focus_alert) flags |= 2U;
    if (flags != 0) feedback = SOUND_NONE;

    bool audio_changed = flags != audio.flags ||
                         state.ui_volume != audio.ui_volume ||
                         state.alarm_volume != audio.alarm_volume ||
                         state.alarm_hz != audio.alarm_hz ||
                         feedback != SOUND_NONE;

    if (audio_changed) {
        audio.flags = flags;
        audio.ui_volume = state.ui_volume;
        audio.alarm_volume = state.alarm_volume;
        audio.alarm_hz = state.alarm_hz;

        if (feedback != SOUND_NONE) {
            audio.feedback_id++;
            audio.feedback = feedback;
        }

        app_alarm_publish(audio);
    }

    app_display_publish(&state);
}

void app_task(void *)
{
    app_runtime_t app;
    initialize_app(app);

    // AppTask ngu trong Event Queue cho den khi co su kien.
    for (;;) {
        app_message_t message = {};
        if (!app_event_receive(&message)) {
            continue;
        }

        event_t event = input_direction(message.event, app.state.encoder_reversed);
        int64_t now = esp_timer_get_time();

        // 1. Cap nhat thoi gian, cam bien, timer va bao thuc.
        int64_t seconds = update_clock(app, message, now);
        update_sensor(app.state, event);
        update_focus(app, now);
        app.alarms.tick(app.state, seconds, now);

        // 2. Khong bat dau phien moi trong luc dang ghi firmware OTA.
        if (is_user_event(event) && !app.state.ring && !app.state.focus_alert &&
            ota_window().busy) {
            event = EV_TICK;
        }

        // 3. Chuyen su kien den dung nhanh xu ly FSM.
        feedback_t feedback = get_feedback(app.state, event);
        if (event == EV_WEB) {
            handle_web_command(app, message, now, feedback);
        } else {
            handle_local_event(app, event, now, feedback);
        }

        // 4. Gui ban sao state cho cac task khac.
        update_date(app, now);
        publish_state(app, feedback);
    }
}
