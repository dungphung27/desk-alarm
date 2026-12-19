#pragma once
#include <type_traits>

enum tab_t { TAB_CLOCK, TAB_FOCUS, TAB_ENV, TAB_WIFI, TAB_COUNT };
enum focus_t { FOCUS_READY, FOCUS_RUNNING, FOCUS_PAUSED, FOCUS_DONE };

// Only AppTask modifies this state. DisplayTask receives a copy.
struct state_t {
    unsigned seconds;
    bool clock_valid, rtc_ok;
    tab_t tab;
    int edit; // 0 none, 1 hour, 2 minute, 3 enable
    int alarm_h, alarm_m, draft_h, draft_m;
    bool enabled, draft_enabled, ring, snooze, focus_alert;
    int focus_min, remaining, total;
    focus_t focus;
    bool wifi_details;
    bool env_ok;
    int temp10, hum10;
};

struct sensor_sample_t {
    bool ok;
    int temp10, hum10;
};

static_assert(std::is_trivially_copyable<state_t>::value, "FreeRTOS queue requires copyable state");
static_assert(std::is_trivially_copyable<sensor_sample_t>::value, "FreeRTOS queue requires copyable sample");
