#include <cassert>
#include <cstdio>
#include <vector>
#include <random>
#include <array>
#include "app_events.hpp"
#include "calendar.hpp"
#include "ota_gate.hpp"

void app_task(void *);
void baseline_app_task(void *);

struct Stop {};
struct TimedEvent {
    app_message_t message;
    int64_t delay;
};
static std::vector<TimedEvent> stream;
static std::vector<std::vector<int64_t>> trace;
static size_t position = 0;
static int64_t now_us = 0;
static OtaGate gate;

int64_t esp_timer_get_time() { return now_us; }
bool app_event_receive(app_message_t *m) {
    if (position == stream.size()) throw Stop{};
    now_us += stream[position].delay;
    *m = stream[position++].message;
    return true;
}
void app_display_publish(const state_t *s) {
    std::vector<int64_t> row = {
        1, s->seconds, s->date, s->clock_valid, s->rtc_ok, s->tab, s->edit,
        s->alarm_selected, s->draft_h, s->draft_m, s->ring_mask, s->snooze_mask,
        s->draft_enabled, s->ring, s->snooze, s->focus_alert, s->focus_min,
        s->remaining, s->total, s->focus, s->wifi_details, s->alarm_hz,
        s->ui_volume, s->alarm_volume, s->encoder_reversed, s->settings_item,
        s->settings_edit, s->env_ok, s->temp10, s->hum10
    };
    for (const auto &a:s->alarms) {
        row.insert(row.end(), {a.hour,a.minute,a.enabled,a.present});
    }
    trace.push_back(row);
}
void app_alarm_publish(const audio_state_t &a) {
    trace.push_back({2,a.flags,a.ui_volume,a.alarm_volume,a.feedback_id,a.feedback,a.alarm_hz});
}
void ota_toggle_unlock(){ gate.toggle(now_us/1000,1234567); trace.push_back({3}); }
ota_window_t ota_window(){ return gate.snapshot(now_us/1000,0x1f0000); }
void storage_restore(state_t &) {}
void storage_offer(const state_t &) {}
bool app_sensor_receive(sensor_sample_t *s){ *s={true,293,716}; return true; }
void app_rtc_request(int seconds,int date){ trace.push_back({4,seconds,date}); }

static std::vector<std::vector<int64_t>> run(void (*task)(void *)) {
    position=0; now_us=0; gate=OtaGate{}; trace.clear();
    try { task(nullptr); } catch (Stop &) {}
    return trace;
}

int main() {
    std::mt19937 rng(63);
    const event_t local[] = {EV_CW,EV_CCW,EV_PRESS,EV_HOLD,EV_BOOT,EV_CLICK,EV_TICK,EV_SENSOR};
    for (int sample=0; sample<20; sample++) {
        stream.clear();
        stream.push_back({{EV_RTC,WEB_CLOCK_SET,38000,calendar::day_index(20261223),1},1000});
        for (int i=0;i<1000;i++) {
            int64_t delay = 10000 + rng()%150000000;
            app_message_t m = {};
            int kind = rng()%5;
            if (kind<3) {
                m.event = local[rng()%8];
            } else if (kind==3) {
                m.event = EV_WEB;
                m.action = static_cast<web_action_t>(rng()%(WEB_ALARM_SLOT_DELETE+1));
                switch(m.action) {
                    case WEB_ALARM_SET: m.a=rng()%25;m.b=rng()%61;m.c=rng()%2; break;
                    case WEB_ALARM_SLOT_SET: m.a=rng()%9;m.b=rng()%25;m.c=rng()%61;m.d=rng()%2; break;
                    case WEB_ALARM_SLOT_TOGGLE: m.a=rng()%9;m.b=rng()%2;break;
                    case WEB_ALARM_SLOT_DELETE: m.a=rng()%9;break;
                    case WEB_FOCUS_SET: m.a=rng()%122; break;
                    case WEB_SETTINGS_SET:m.a=rng()%102;m.b=rng()%102;m.c=rng()%2;break;
                    case WEB_ALARM_HZ_SET:m.a=1300+rng()%5000;break;
                    case WEB_SOUND_TEST:m.a=rng()%2;break;
                    case WEB_CLOCK_SET:m.a=rng()%86401;m.b=20261223+rng()%3;break;
                    default:break;
                }
            } else {
                m.event = EV_RTC;
                m.a=rng()%86400;
                m.b=calendar::day_index(20261223+rng()%3);
                m.c=rng()%3-1;
            }
            stream.push_back({m,delay});
        }
        auto before=run(baseline_app_task);
        auto after=run(app_task);
        assert(before==after);
    }
    puts("PASS: V6.3 vs V6.4 differential FSM/state/audio/RTC traces, 20,020 events");
}
