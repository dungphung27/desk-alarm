#pragma once
#include "app_state.hpp"
#include <cstdint>
#include <array>

inline unsigned alarm_bit(int i) { return 1U<<i; }
inline bool valid_alarm_slot(int i){return i>=0 && i<ALARM_SLOTS;}
inline int enabled_alarms(const state_t &s) {
    int n=0; for(const auto &a:s.alarms)if(a.present&&a.enabled)++n;return n;
}
inline int next_alarm_slot(const state_t &s) {
    int chosen=-1;unsigned best=86401;
    if(!s.clock_valid)return -1;
    for(int i=0;i<ALARM_SLOTS;++i){
        const auto &a=s.alarms[i];if(!a.present||!a.enabled)continue;
        unsigned delta=(static_cast<unsigned>(a.hour*3600+a.minute*60)+86400-s.seconds)%86400;
        if(!delta)delta=86400; // the current minute is already due
        if(delta<best){best=delta;chosen=i;}
    }
    return chosen;
}
struct AlarmSchedule {
    int64_t last_minute=-1;
    std::array<int64_t,ALARM_SLOTS> fired{}, snooze_due{};
    AlarmSchedule(){fired.fill(-1);snooze_due.fill(-1);}
    void sync(int64_t minute){last_minute=minute;}
    static void flags(state_t &s){s.ring=s.ring_mask!=0;s.snooze=s.snooze_mask!=0;}
    void cancel(state_t &s,int i){
        if(!valid_alarm_slot(i))return;
        s.ring_mask&=~alarm_bit(i);s.snooze_mask&=~alarm_bit(i);snooze_due[i]=-1;
        flags(s);
    }
    void stop_all(state_t &s){
        s.ring_mask=s.snooze_mask=0;snooze_due.fill(-1);flags(s);
    }
    void snooze_ringing(state_t &s,int64_t due){
        for(int i=0;i<ALARM_SLOTS;++i)if(s.ring_mask&alarm_bit(i)){
            s.snooze_mask|=alarm_bit(i);snooze_due[i]=due;
        }
        s.ring_mask=0;flags(s);
    }
    void tick(state_t &s,int64_t wall_seconds,int64_t now){
        const int64_t minute=wall_seconds/60;
        if(s.clock_valid&&minute!=last_minute){
            last_minute=minute;
            for(int i=0;i<ALARM_SLOTS;++i){
                const auto &a=s.alarms[i];
                if(a.present&&a.enabled&&minute%1440==a.hour*60+a.minute&&fired[i]!=minute){
                    fired[i]=minute;s.ring_mask|=alarm_bit(i);
                    s.snooze_mask&=~alarm_bit(i);snooze_due[i]=-1;
                }
            }
        }
        for(int i=0;i<ALARM_SLOTS;++i)if(snooze_due[i]>=0&&now>=snooze_due[i]){
            snooze_due[i]=-1;s.snooze_mask&=~alarm_bit(i);
            if(s.alarms[i].present&&s.alarms[i].enabled)s.ring_mask|=alarm_bit(i);
        }
        flags(s);
    }
};
