#include "tasks.hpp"
#include "encoder.hpp"
#include "app_events.hpp"
#include "esp_timer.h"
#include "esp_err.h"
#include "driver/gpio.h"

typedef struct {
    int raw, stable;
    int64_t changed, pressed;
    bool held, armed;
} button_t;

void input_buttons_init(void)
{
    gpio_config_t config{};
    config.pin_bit_mask = (1ULL << ENC_SW) | (1ULL << BOOT_SW);
    #if ENABLE_EXTERNAL_BUTTON
    config.pin_bit_mask |= 1ULL << SNOOZE_SW;
#endif
    config.mode = GPIO_MODE_INPUT;
    config.pull_up_en = GPIO_PULLUP_ENABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&config));
}

static void button_poll(button_t *b, gpio_num_t pin, bool enc)
{
    int v = gpio_get_level(pin);
    int64_t now = esp_timer_get_time();
    if (v != b->raw) { b->raw = v; b->changed = now; }
    if (b->stable != b->raw && now - b->changed >= BUTTON_DEBOUNCE_US) {
        b->stable = b->raw;
        if (!b->stable) {
            b->pressed = now;
            b->held = false;
            if (b->armed) app_event_send(enc ? EV_CLICK : EV_BOOT);
        } else {
            if (enc && b->armed && !b->held) app_event_send(EV_PRESS);
            b->armed = true;
        }
    }
    if (enc && b->armed && !b->stable && !b->held && now - b->pressed >= BUTTON_HOLD_US) {
        b->held = true;
        app_event_send(EV_HOLD);
    }
}

void input_task(void *arg)
{
    (void)arg;
    int e = gpio_get_level(ENC_SW), b = gpio_get_level(BOOT_SW);
    button_t enc{};
    enc.raw = enc.stable = e;
    enc.armed = e != 0;
    button_t boot{};
    boot.raw = boot.stable = b;
    boot.armed = b != 0;
    #if ENABLE_EXTERNAL_BUTTON
    button_t external{};
    external.raw = external.stable = gpio_get_level(SNOOZE_SW);
    external.armed = external.raw != 0;
#endif
    TickType_t wait = pdMS_TO_TICKS(BUTTON_POLL_MS);
    if (!wait) wait = 1;
    for (;;) {
        int step = encoder_wait_step(wait);
        if (step > 0) app_event_send(EV_CW);
        else if (step < 0) app_event_send(EV_CCW);
        button_poll(&enc, ENC_SW, true);
        button_poll(&boot, BOOT_SW, false);
#if ENABLE_EXTERNAL_BUTTON
        button_poll(&external, SNOOZE_SW, false);
#endif
    }
}
