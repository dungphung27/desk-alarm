#pragma once
#include <cstdint>
#include "app_state.hpp"

// Fixed-size versioned record. Do not persist raw state_t or task timestamps.
struct clock_record_t {
    uint32_t version, hour, minute, enabled, focus_min, remaining, focus;
};
static_assert(sizeof(clock_record_t) == 28, "NVS record layout changed");
constexpr uint32_t CLOCK_RECORD_VERSION = 1;
constexpr uint32_t FOCUS_CHECKPOINT_SECONDS = 30;

inline bool clock_record_valid(const clock_record_t &r) {
    if (r.version != CLOCK_RECORD_VERSION || r.hour >= 24 || r.minute >= 60 ||
        r.enabled > 1 || r.focus_min < 1 || r.focus_min > 120 ||
        r.focus > FOCUS_DONE || r.remaining > r.focus_min * 60) return false;
    if (r.focus == FOCUS_READY) return r.remaining == r.focus_min * 60;
    if (r.focus == FOCUS_DONE) return r.remaining == 0;
    return r.remaining > 0;
}
inline clock_record_t clock_record_from_state(const state_t &s) {
    return {CLOCK_RECORD_VERSION, static_cast<uint32_t>(s.alarm_h),
        static_cast<uint32_t>(s.alarm_m), static_cast<uint32_t>(s.enabled),
        static_cast<uint32_t>(s.focus_min), static_cast<uint32_t>(s.remaining),
        static_cast<uint32_t>(s.focus)};
}
inline bool clock_record_equal(const clock_record_t &a, const clock_record_t &b) {
    return a.version==b.version && a.hour==b.hour && a.minute==b.minute &&
        a.enabled==b.enabled && a.focus_min==b.focus_min && a.remaining==b.remaining && a.focus==b.focus;
}
inline bool clock_record_due(const clock_record_t &a, const clock_record_t &b) {
    if (a.version!=b.version || a.hour!=b.hour || a.minute!=b.minute || a.enabled!=b.enabled ||
        a.focus_min!=b.focus_min || a.focus!=b.focus) return true;
    if (a.focus != FOCUS_RUNNING) return a.remaining!=b.remaining;
    return a.remaining > b.remaining ? a.remaining-b.remaining >= FOCUS_CHECKPOINT_SECONDS
                                     : b.remaining-a.remaining >= FOCUS_CHECKPOINT_SECONDS;
}
inline bool clock_record_restore(const clock_record_t &r, state_t &s) {
    if (!clock_record_valid(r)) return false;
    s.alarm_h = r.hour; s.alarm_m = r.minute; s.enabled = r.enabled != 0;
    s.focus_min = r.focus_min; s.total = r.focus_min*60; s.remaining = r.remaining;
    // Power-off time does not count as study time; explicit resume required.
    s.focus = r.focus == FOCUS_RUNNING ? FOCUS_PAUSED : static_cast<focus_t>(r.focus);
    s.ring = s.snooze = s.focus_alert = false;
    return true;
}
