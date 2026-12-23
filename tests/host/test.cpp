#include <cassert>
#include <cstdio>
#include <vector>
#include <stdexcept>
#include <cstring>
#include "app_events.hpp"
#include "calendar.hpp"
#include "alarm_schedule.hpp"
#include "ota_gate.hpp"
#include "storage_record.hpp"
#include "storage_service.hpp"
#include "wifi_service.hpp"
#include "graphics.hpp"
#include "buzzer.hpp"
#include "tasks.hpp"
#include "app_fsm.hpp"
#include "../../main/tasks/display_task.cpp" // exercise actual renderer

struct stop_test {};
static int64_t now_us=0;
static std::vector<app_message_t> inputs;
static std::vector<state_t> states;
static std::vector<audio_state_t> audio_states;
static size_t input_index=0;
int64_t esp_timer_get_time(){return now_us;}
bool app_event_receive(app_message_t *m){
    if(input_index==inputs.size())throw stop_test{};
    *m=inputs[input_index++]; now_us+=100000; return true;
}
void app_display_publish(const state_t *s){ states.push_back(*s); }
void app_alarm_publish(const audio_state_t &s){ audio_states.push_back(s); }
static OtaGate simulated_gate;
void ota_toggle_unlock(){simulated_gate.toggle(now_us/1000,1234567);}
ota_window_t ota_window(){return simulated_gate.snapshot(now_us/1000,0x1f0000);}
void storage_restore(state_t &) {}
void storage_offer(const state_t &) {}
bool app_sensor_receive(sensor_sample_t *s){ *s={true,293,716}; return true; }
void app_rtc_request(int,int){}
bool app_display_receive(state_t *,TickType_t){return false;}
bool network_snapshot(network_state_t *){return false;}
void oled_flush(const uint8_t *){}
static std::vector<audio_state_t> sounds;
static size_t sound_index=0;
static std::vector<std::pair<unsigned,int>> tones;
void buzzer_tone(unsigned hz,int vol){tones.emplace_back(hz,vol);}
bool app_alarm_receive(audio_state_t *a,TickType_t timeout) {
    if(sound_index<sounds.size()) { *a=sounds[sound_index++]; now_us+=50000; return true; }
    if(timeout==portMAX_DELAY)throw stop_test{};
    now_us+=10000LL*(timeout ? timeout : 1); return false;
}
static void event(event_t e){ inputs.push_back({e,WEB_CLOCK_SET,0,0,0}); }
static void web(web_action_t action,int a=0,int b=0,int c=0,int d=0){inputs.push_back({EV_WEB,action,a,b,c,d});}
static void export_pbm(const char *path,const state_t &state){
    render(&state);const uint8_t *fb=gfx_buffer();
    FILE *f=fopen(path,"w");assert(f);fprintf(f,"P1\n128 64\n");
    for(int y=0;y<64;++y){for(int x=0;x<128;++x)fprintf(f,"%d ",!(fb[x+128*(y/8)]&(1<<(y%8))));fprintf(f,"\n");}fclose(f);
}
int main(){
    // Clock + environmental readings; click; FOCUS normal then reversed.
    inputs.push_back({EV_RTC,WEB_CLOCK_SET,10*3600+42*60,calendar::day_index(20261223),1});
    event(EV_SENSOR); event(EV_CLICK);
    event(EV_BOOT); event(EV_BOOT); event(EV_CW);
    web(WEB_SETTINGS_SET,15,60,1); event(EV_CW);
    event(EV_PRESS);
    event(EV_BOOT); event(EV_BOOT); event(EV_BOOT); // SETTINGS
    event(EV_PRESS); event(EV_CCW); event(EV_PRESS); // edit effects, +5 with reversed direction
    event(EV_CCW); event(EV_PRESS); event(EV_CCW); event(EV_PRESS); // alarm +5
    event(EV_CCW); event(EV_PRESS); // toggle direction
    event(EV_BOOT);
    web(WEB_SETTINGS_SET,0,0,0); web(WEB_SOUND_TEST,1);
    try{app_task(nullptr);}catch(stop_test&){}
    assert(states.size()==inputs.size()+1);
    assert(states[0].ui_volume==20 && states[0].alarm_volume==100);
    assert(states[0].date==0 && states[1].date==20261223);
    assert(states[3].env_ok && states[3].clock_valid);
    assert(states[6].focus_min==26);
    assert(states[8].focus_min==25 && states[8].encoder_reversed);
    assert(states[9].focus==FOCUS_RUNNING);
    assert(states[12].tab==TAB_SETTINGS);
    assert(states[14].ui_volume==20);
    assert(states[18].alarm_volume==65);
    assert(!states[21].encoder_reversed);
    assert(states[22].tab==TAB_CLOCK && states[22].focus==FOCUS_RUNNING);
    assert(states.back().ui_volume==0 && states.back().alarm_volume==0);
    assert(audio_states.back().feedback==SOUND_ALARM_TEST);
    // Old record can be restored without touching separate settings.
    state_t restored=states[21];clock_record_t old{1,6,30,1,25,1000,FOCUS_RUNNING};
    assert(clock_record_restore(old,restored));assert(restored.focus==FOCUS_PAUSED && restored.remaining==1000);
    assert(restored.alarms[0].hour==6 && restored.alarms[0].minute==30 && restored.ui_volume==20);
    assert(settings_restore({1,10,91,1},restored));
    assert(restored.ui_volume==10&&restored.alarm_volume==91&&restored.encoder_reversed);
    assert(!settings_restore({1,101,91,1},restored));
    assert(sizeof(clock_record_t)==28);
    // Actual AlarmTask: feedback, preview, alarm preemption, mute, then focus completion.
    sounds={{0,20,80,1,SOUND_TURN,3000},{0,20,80,2,SOUND_PRESS,3000},
            {0,20,80,3,SOUND_ALARM_TEST,3000},{1,20,80,3,SOUND_ALARM_TEST,3000},
            {3,20,0,3,SOUND_ALARM_TEST,3000},{2,20,60,3,SOUND_ALARM_TEST,3100},
            {0,0,60,4,SOUND_TURN,3100}};
    try{alarm_task(nullptr);}catch(stop_test&){}
    assert(std::find(tones.begin(),tones.end(),std::make_pair(2700u,20))!=tones.end());
    assert(std::find(tones.begin(),tones.end(),std::make_pair(1900u,20))!=tones.end());
    assert(std::find(tones.begin(),tones.end(),std::make_pair(3000u,80))!=tones.end());
    assert(std::find(tones.begin(),tones.end(),std::make_pair(3000u,0))!=tones.end());
    assert(std::find(tones.begin(),tones.end(),std::make_pair(3100u,60))!=tones.end());
    assert(tones.back().first==0);
    sounds={{2,20,100,0,SOUND_NONE,3400}}; sound_index=0; tones.clear();
    try{alarm_task(nullptr);}catch(stop_test&){}
    assert(std::count(tones.begin(),tones.end(),std::make_pair(3400u,100))==9);
    assert(tones.back().first==0);
    state_t sample=states[22];sample.remaining=17*60+21;sample.seconds=10*3600+42*60+28;sample.alarms[0]={6,30,true,true};
    export_pbm("clock_running.pbm",sample);
    auto pixel_on=[](int x,int y) { return (gfx_buffer()[x+128*(y/8)]&(1u<<(y%8)))!=0; };
    assert(pixel_on(0,59) && pixel_on(127,59));
    sample.focus=FOCUS_PAUSED;
    export_pbm("clock.pbm",sample);
    assert(!pixel_on(0,59) && !pixel_on(127,59));
    export_pbm("settings.pbm",states[21]);

    // Round-trip every day of the DS3231 supported century.
    assert(calendar::day_index(20000229)>=0);
    assert(calendar::day_index(20260229)==-1);
    assert(calendar::day_index(20260431)==-1);
    assert(calendar::date_from_day(0)==20000101);
    assert(calendar::date_from_day(calendar::day_count-1)==20991231);
    assert(calendar::date_from_day(calendar::day_count)==0);
    for(int day=0;day<calendar::day_count;++day)
        assert(calendar::day_index(calendar::date_from_day(day))==day);
    // Browser sync, midnight rollover and invalid-date rejection in actual AppTask.
    inputs.clear(); states.clear(); input_index=0; now_us=0;
    web(WEB_CLOCK_SET,86399,20261231);
    for(int n=0;n<12;++n)event(EV_TICK);
    web(WEB_CLOCK_SET,12,20260229); // invalid, must not replace date
    try{app_task(nullptr);}catch(stop_test&){}
    assert(states[1].date==20261231);
    assert(states.back().date==20270101 && states.back().seconds==0);
    // PIN must be locally opened, expires, is one-shot, and locks after 5 failures.
    OtaGate pin;
    assert(!pin.begin(0,10000000));
    pin.toggle(100,0);
    assert(pin.snapshot(100,0x1f0000).code==10000000);
    assert(!pin.begin(180101,10000000));
    pin.toggle(180200,42);
    for(int i=0;i<5;++i)assert(!pin.begin(180300,12345678));
    assert(!pin.snapshot(180300,0x1f0000).open);
    pin.toggle(180500,42);
    assert(pin.begin(180501,10000042));
    assert(!pin.begin(180502,10000042));
    pin.set_progress(36); assert(pin.snapshot(180503,0x1f0000).busy && pin.snapshot(180503,0x1f0000).progress==36);
    pin.finish_failure(); assert(!pin.busy()&&!pin.open(180505));
    web(WEB_ALARM_HZ_SET,3500);
    try{app_task(nullptr);}catch(stop_test&){}
    assert(states.back().alarm_hz==3500);
    // Scheduler: simultaneous alarms, individual snooze, disable/delete, and
    // daily recurrence. Old V6.2 record migrates slot 1 and the new list validates.
    state_t multi{};multi.clock_valid=true;multi.seconds=6*3600+30*60;
    multi.alarms[0]={6,30,true,true};multi.alarms[1]={6,30,true,true};multi.alarms[2]={6,31,true,true};
    AlarmSchedule sched;
    sched.tick(multi,6*3600+30*60,0);assert(multi.ring_mask==3);
    sched.snooze_ringing(multi,300000000);assert(multi.snooze_mask==3&&!multi.ring);
    multi.alarms[1].enabled=false;sched.cancel(multi,1);assert(multi.snooze_mask==1);
    sched.tick(multi,6*3600+31*60,60000000);assert(multi.ring_mask==4);
    sched.snooze_ringing(multi,360000000);
    sched.tick(multi,6*3600+35*60,300000000);assert(multi.ring_mask==1&&multi.snooze_mask==4);
    sched.stop_all(multi);assert(!multi.ring&&!multi.snooze);
    sched.tick(multi,6*3600+35*60+1,300100000);assert(!multi.ring);
    sched.tick(multi,86400+6*3600+30*60,1000000000);assert(multi.ring_mask==1);
    auto record=alarms_record_from_state(multi);assert(alarms_record_valid(record));
    state_t recovered{};assert(alarms_record_restore(record,recovered));assert(recovered.alarms[2].enabled&&!recovered.alarms[1].enabled);
    multi.tab=TAB_ALARM;multi.alarm_selected=2;multi.alarms[3]={12,0,false,true};export_pbm("alarms.pbm",multi);
    // Full AppTask: Web add/toggle/delete and local encoder edit.
    inputs.clear();states.clear();input_index=0;now_us=0;
    web(WEB_ALARM_SLOT_SET,1,8,15,1);web(WEB_ALARM_SLOT_SET,2,9,20,1);
    web(WEB_ALARM_SLOT_TOGGLE,1,0);event(EV_BOOT);event(EV_CW);event(EV_PRESS);event(EV_HOLD);event(EV_CW);event(EV_PRESS);event(EV_CW);event(EV_PRESS);event(EV_PRESS);
    web(WEB_ALARM_SLOT_DELETE,2);
    try{app_task(nullptr);}catch(stop_test&){}
    assert(states.back().alarms[1].present&&states.back().alarms[1].enabled);
    assert(states.back().alarms[1].hour==9&&states.back().alarms[1].minute==16);
    assert(!states.back().alarms[2].present);
    printf("PASS: multiple alarms, duplicate times, independent snooze, daily recurrence, persistence and local/Web CRUD\n");
    printf("PASS: OTA PIN expiry, attempt limits, one-shot authorization and tuned repeated alert\n");
    printf("PASS: calendar round-trip, midnight rollover, invalid date, and conditional CLOCK progress bar\n");
    printf("PASS: FSM navigation, runtime reverse, volume edits, focus continuity, v5 storage compatibility, audio priority/mute, OLED framebuffer generation\n");
}
