#include "app_events.hpp"

// FIFO cua cac su kien; ba mailbox giu ban sao moi nhat.
static QueueHandle_t events = nullptr;
static QueueHandle_t display = nullptr;
static QueueHandle_t alarm = nullptr;
static QueueHandle_t snapshot = nullptr;
#if ENABLE_RTC
static QueueHandle_t rtc_requests = nullptr;
#endif
#if ENABLE_DHT22
static QueueHandle_t sensor_queue = nullptr;
#endif

bool app_events_init(void)
{
    events = xQueueCreate(48, sizeof(app_message_t));
#if ENABLE_RTC
    rtc_requests = xQueueCreate(1, sizeof(rtc_set_t));
    if (rtc_requests == nullptr) {
        return false;
    }
#endif
    snapshot = xQueueCreate(1, sizeof(state_t));
    display = xQueueCreate(1, sizeof(state_t));
    alarm = xQueueCreate(1, sizeof(audio_state_t));
#if ENABLE_DHT22
    sensor_queue = xQueueCreate(1, sizeof(sensor_sample_t));
    if (sensor_queue == nullptr) {
        return false;
    }
#endif
    return events && display && alarm && snapshot;
}

void app_event_send(event_t event)
{
    app_message_t message = {};
    message.event = event;
    xQueueSend(events, &message, portMAX_DELAY);
}

bool app_event_receive(app_message_t *message)
{
    return xQueueReceive(events, message, portMAX_DELAY) == pdTRUE;
}
bool app_web_send(web_action_t action, int a, int b, int c, int d)
{
    app_message_t message{EV_WEB, action, a, b, c, d};
    return xQueueSend(events, &message, 0) == pdTRUE;
}
bool app_state_snapshot(state_t *state)
{
    return xQueuePeek(snapshot, state, 0) == pdTRUE;
}

void app_display_publish(const state_t *state)
{
    xQueueOverwrite(display, state);
    xQueueOverwrite(snapshot, state);
}

bool app_display_receive(state_t *state, TickType_t timeout)
{
    return xQueueReceive(display, state, timeout) == pdTRUE;
}

void app_alarm_publish(const audio_state_t &audio)
{
    xQueueOverwrite(alarm, &audio);
}

bool app_alarm_receive(audio_state_t *audio, TickType_t timeout)
{
    return xQueueReceive(alarm, audio, timeout) == pdTRUE;
}

#if ENABLE_DHT22
void app_sensor_publish(const sensor_sample_t *sample)
{
    xQueueOverwrite(sensor_queue, sample);
    app_event_send(EV_SENSOR);
}

bool app_sensor_receive(sensor_sample_t *sample)
{
    return xQueueReceive(sensor_queue, sample, 0) == pdTRUE;
}
#endif

#if ENABLE_RTC
void app_rtc_publish(int seconds, int day, int valid)
{
    app_message_t message = {EV_RTC, WEB_CLOCK_SET, seconds, day, valid};
    xQueueSend(events, &message, portMAX_DELAY);
}

void app_rtc_request(int seconds, int date)
{
    rtc_set_t request = {seconds, date};
    xQueueOverwrite(rtc_requests, &request);
}

bool app_rtc_take(rtc_set_t *request)
{
    return xQueueReceive(rtc_requests, request, 0) == pdTRUE;
}
#endif
