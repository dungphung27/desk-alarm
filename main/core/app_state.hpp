#pragma once
#include <type_traits>

enum tab_t { TAB_CLOCK, TAB_ALARM, TAB_FOCUS, TAB_ENV, TAB_WIFI, TAB_SETTINGS, TAB_COUNT };
enum focus_t { FOCUS_READY, FOCUS_RUNNING, FOCUS_PAUSED, FOCUS_DONE };

constexpr int ALARM_SLOTS=8;
struct alarm_slot_t { int hour, minute; bool enabled, present; };

// Only AppTask modifies this state. DisplayTask receives a copy.
struct state_t {
    unsigned seconds;
    unsigned date; // YYYYMMDD; zero until a valid RTC or browser date is received
    bool clock_valid, rtc_ok;
    tab_t tab;
    int edit; // 0 none, 1 hour, 2 minute, 3 enable
    alarm_slot_t alarms[ALARM_SLOTS];
    int alarm_selected, draft_h, draft_m;
    unsigned ring_mask, snooze_mask;
    bool draft_enabled, ring, snooze, focus_alert;
    int focus_min, remaining, total;
    focus_t focus;
    bool wifi_details;
    int alarm_hz;
    int ui_volume, alarm_volume; // 0..100, 0 mutes
    bool encoder_reversed;
    int settings_item; // 0 effects, 1 alarm, 2 direction, 3 alarm Hz, 4 OTA
    bool settings_edit;
    bool env_ok;
    int temp10, hum10;
};

struct sensor_sample_t {
    bool ok;
    int temp10, hum10;
};

static_assert(std::is_trivially_copyable<state_t>::value, "FreeRTOS queue requires copyable state");
static_assert(std::is_trivially_copyable<sensor_sample_t>::value, "FreeRTOS queue requires copyable sample");
