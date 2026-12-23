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
    return {CLOCK_RECORD_VERSION, static_cast<uint32_t>(s.alarms[0].hour),
        static_cast<uint32_t>(s.alarms[0].minute), static_cast<uint32_t>(s.alarms[0].enabled),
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
    s.alarms[0].hour = r.hour; s.alarms[0].minute = r.minute; s.alarms[0].enabled = r.enabled != 0; s.alarms[0].present=true;
    s.focus_min = r.focus_min; s.total = r.focus_min*60; s.remaining = r.remaining;
    // Power-off time does not count as study time; explicit resume required.
    s.focus = r.focus == FOCUS_RUNNING ? FOCUS_PAUSED : static_cast<focus_t>(r.focus);
    s.ring = s.snooze = s.focus_alert = false; s.ring_mask=s.snooze_mask=0;
    return true;
}

// A separate key preserves the exact v5 state_v1 layout and old alarm/focus.
struct settings_record_t {
    uint32_t version, ui_volume, alarm_volume, reversed;
};
static_assert(sizeof(settings_record_t)==16, "Settings NVS record layout changed");
inline bool settings_valid(const settings_record_t &r) {
    return r.version==1 && r.ui_volume<=100 && r.alarm_volume<=100 && r.reversed<=1;
}
inline settings_record_t settings_from_state(const state_t &s) {
    return {1, static_cast<uint32_t>(s.ui_volume), static_cast<uint32_t>(s.alarm_volume),
        static_cast<uint32_t>(s.encoder_reversed)};
}
inline bool settings_equal(const settings_record_t &a, const settings_record_t &b) {
    return a.version==b.version && a.ui_volume==b.ui_volume && a.alarm_volume==b.alarm_volume && a.reversed==b.reversed;
}
inline bool settings_restore(const settings_record_t &r, state_t &s) {
    if (!settings_valid(r)) return false;
    s.ui_volume = r.ui_volume; s.alarm_volume = r.alarm_volume; s.encoder_reversed = r.reversed != 0;
    return true;
}


// Separate versioned alarm list; old V6.2 single-alarm key remains readable.
struct alarm_entry_record_t { uint8_t hour,minute,enabled,present; };
struct alarms_record_t { uint32_t version; alarm_entry_record_t slots[ALARM_SLOTS]; };
static_assert(sizeof(alarms_record_t)==36,"Alarm record layout");
inline bool alarms_record_valid(const alarms_record_t &r){
    if(r.version!=1)return false;
    for(const auto &a:r.slots)
        if(a.hour>=24||a.minute>=60||a.enabled>1||a.present>1||(a.enabled&&!a.present))return false;
    return true;
}
inline alarms_record_t alarms_record_from_state(const state_t &s){
    alarms_record_t r{};r.version=1;
    for(int i=0;i<ALARM_SLOTS;++i){
        const auto &a=s.alarms[i];
        r.slots[i]={static_cast<uint8_t>(a.hour),static_cast<uint8_t>(a.minute),
            static_cast<uint8_t>(a.enabled),static_cast<uint8_t>(a.present)};
    }return r;
}
inline bool alarms_record_equal(const alarms_record_t &a,const alarms_record_t &b){
    if(a.version!=b.version)return false;
    for(int i=0;i<ALARM_SLOTS;++i){
        const auto &x=a.slots[i],&y=b.slots[i];
        if(x.hour!=y.hour||x.minute!=y.minute||x.enabled!=y.enabled||x.present!=y.present)return false;
    }return true;
}
inline bool alarms_record_restore(const alarms_record_t &r,state_t &s){
    if(!alarms_record_valid(r))return false;
    for(int i=0;i<ALARM_SLOTS;++i){const auto &a=r.slots[i];s.alarms[i]={a.hour,a.minute,a.enabled!=0,a.present!=0};}
    return true;
}
