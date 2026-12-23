#pragma once
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "app_state.hpp"
#include "app_config.hpp"

enum event_t { EV_TICK, EV_CW, EV_CCW, EV_PRESS, EV_HOLD, EV_BOOT, EV_SENSOR, EV_WEB, EV_RTC, EV_CLICK };

bool app_events_init(void);
void app_event_send(event_t event);
enum web_action_t { WEB_ALARM_SET, WEB_ALARM_STOP, WEB_ALARM_SNOOZE, WEB_FOCUS_SET, WEB_FOCUS_START, WEB_FOCUS_PAUSE, WEB_FOCUS_RESET, WEB_FOCUS_ACK, WEB_CLOCK_SET, WEB_SETTINGS_SET, WEB_SOUND_TEST, WEB_ALARM_HZ_SET, WEB_ALARM_SLOT_SET, WEB_ALARM_SLOT_TOGGLE, WEB_ALARM_SLOT_DELETE };
struct app_message_t { event_t event; web_action_t action; int a, b, c; int d=0; };
bool app_event_receive(app_message_t *message);
bool app_web_send(web_action_t action, int a = 0, int b = 0, int c = 0, int d = 0);
bool app_state_snapshot(state_t *state);
void app_display_publish(const state_t *state);
bool app_display_receive(state_t *state, TickType_t timeout = portMAX_DELAY);
enum feedback_t { SOUND_NONE, SOUND_TURN, SOUND_PRESS, SOUND_ALARM_TEST };
struct audio_state_t {
    unsigned flags;
    int ui_volume, alarm_volume;
    unsigned feedback_id;
    feedback_t feedback;
    int alarm_hz;
};
void app_alarm_publish(const audio_state_t &audio);
bool app_alarm_receive(audio_state_t *audio, TickType_t timeout = portMAX_DELAY);
#if ENABLE_RTC
struct rtc_set_t { int seconds, date; };
void app_rtc_publish(int seconds, int day, int valid);
void app_rtc_request(int seconds, int date);
bool app_rtc_take(rtc_set_t *request);
#endif
#if ENABLE_DHT22
void app_sensor_publish(const sensor_sample_t *sample);
bool app_sensor_receive(sensor_sample_t *sample);
#endif
