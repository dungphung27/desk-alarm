#include "tasks.hpp"
#include "input_gpio.hpp"
#include "encoder.hpp"
#include "app_events.hpp"
#include "esp_timer.h"
#include "esp_log.h"

// Moi nut co trang thai rieng. Muc 0 la nhan, muc 1 la nha.
// Thoi han bang 0 nghia la khong co timer dang cho.
struct button_t {
    gpio_num_t pin;
    bool encoder;
    int raw = 1;
    int stable = 1;
    bool armed = false;
    bool held = false;
    int64_t debounce_at = 0;
    int64_t hold_at = 0;
};

static button_t buttons[] = {
    {ENC_SW, true},
    {BOOT_SW, false},
#if ENABLE_EXTERNAL_BUTTON
    {SNOOZE_SW, false},
#endif
};

static const int button_count = sizeof(buttons) / sizeof(buttons[0]);

static void reset_inputs(void)
{
    encoder_reset(input_gpio_encoder_level());

    for (int i = 0; i < button_count; i++) {
        button_t *button = &buttons[i];
        button->raw = gpio_get_level(button->pin);
        button->stable = button->raw;
        // Neu nut dang bi giu luc khoi dong, doi nha truoc khi nhan su kien.
        button->armed = (button->raw != 0);
        button->held = false;
        button->debounce_at = 0;
        button->hold_at = 0;
    }
}

static void process_button_edge(button_t *button, int level, int64_t now)
{
    if (level == button->raw) {
        return;
    }

    button->raw = level;

    // Moi canh moi bat dau lai thoi han chong doi 25 ms.
    if (button->raw == button->stable) {
        button->debounce_at = 0;
    } else {
        button->debounce_at = now + BUTTON_DEBOUNCE_US;
    }
}

static void confirm_button(button_t *button, int64_t now)
{
    button->debounce_at = 0;
    button->stable = button->raw;

    if (button->stable == 0) {
        button->held = false;

        if (!button->armed) {
            return;
        }
        if (button->encoder) {
            app_event_send(EV_CLICK);
            button->hold_at = now + BUTTON_HOLD_US;
        } else {
            app_event_send(EV_BOOT);
        }
    } else {
        // Khi nha nut, huy moc nhan giu.
        button->hold_at = 0;
        if (button->encoder && button->armed && !button->held) {
            app_event_send(EV_PRESS);
        }
        button->armed = true;
    }
}

static int64_t earlier_deadline(int64_t first, int64_t second)
{
    if (first == 0) {
        return second;
    }
    if (second == 0 || first <= second) {
        return first;
    }
    return second;
}

static int64_t next_deadline(void)
{
    int64_t next = 0;
    for (int i = 0; i < button_count; i++) {
        next = earlier_deadline(next, buttons[i].debounce_at);
        next = earlier_deadline(next, buttons[i].hold_at);
    }
    return next;
}

// Xu ly cac timer mot lan theo thu tu thoi gian.
// Chong doi duoc xu ly truoc nhan giu neu trung thoi diem.
static void process_deadlines(int64_t now)
{
    int64_t next = next_deadline();

    while (next != 0 && next <= now) {
        for (int i = 0; i < button_count; i++) {
            if (buttons[i].debounce_at == next) {
                confirm_button(&buttons[i], next);
            }
        }

        for (int i = 0; i < button_count; i++) {
            button_t *button = &buttons[i];
            if (button->hold_at == next) {
                button->hold_at = 0;
                button->held = true;
                app_event_send(EV_HOLD);
            }
        }

        next = next_deadline();
    }
}

static TickType_t input_wait_time(void)
{
    int64_t next = next_deadline();

    if (next == 0) {
        return portMAX_DELAY; // Khong co timer: ngu cho den khi co ngat.
    }

    int64_t remaining = next - esp_timer_get_time();
    if (remaining <= 0) {
        return 0;
    }

    // Lam tron len tick gan nhat, khong thuc day lien tuc moi 10 ms.
    const int64_t tick_us = 1000000LL / configTICK_RATE_HZ;
    TickType_t ticks = (remaining + tick_us - 1) / tick_us;
    return ticks;
}

static void process_input_edge(const input_edge_t *edge, int64_t now)
{
    if (edge->pin == ENC_A || edge->pin == ENC_B) {
        int step = encoder_decode_step(edge->level);
        if (step > 0) {
            app_event_send(EV_CW);
        } else if (step < 0) {
            app_event_send(EV_CCW);
        }
        return;
    }

    for (int i = 0; i < button_count; i++) {
        if (buttons[i].pin == edge->pin) {
            process_button_edge(&buttons[i], edge->level, now);
            return;
        }
    }
}

void input_task(void *)
{
    reset_inputs();

    uint32_t known_drops = input_gpio_dropped();
    int64_t processed_until = esp_timer_get_time();
    input_gpio_enable();

    // Vong doi FreeRTOS Task. Khong phai busy loop: luon cho queue/timer.
    for (;;) {
        input_edge_t edge = {};
        bool received = input_gpio_receive(&edge, input_wait_time());

        int64_t now = esp_timer_get_time();
        if (!received) {
            // Neu ngat den cung luc timeout, uu tien duyet su kien trong queue.
            received = input_gpio_receive(&edge, 0);
        }

        uint32_t drops = input_gpio_dropped();
        if (drops != known_drops) {
            // Mat canh: bo backlog khong con day du, dong bo lai cac chan.
            // Khong tao nhan ao / nhan giu ao. Chi tat ngat cac nut, khong tat RTC.
            input_gpio_disable();
            known_drops = input_gpio_dropped();
            input_gpio_clear();
            reset_inputs();
            processed_until = esp_timer_get_time();
            input_gpio_enable();
            ESP_LOGW("INPUT", "Queue overflow; resync, dropped=%u",
                     (unsigned)known_drops);
            continue;
        }

        if (received) {
            // Duoi tai cao, dung timestamp ISR de giu thu tu canh va timer.
            now = edge.time_us;
        }
        if (now < processed_until) {
            now = processed_until;
        }

        process_deadlines(now);
        processed_until = now;

        if (received) {
            process_input_edge(&edge, now);
        }
    }
}
