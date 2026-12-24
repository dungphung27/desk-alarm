#include "tasks.hpp"
#include "app_events.hpp"
#include "buzzer.hpp"
#include "esp_timer.h"

// AlarmTask la task duy nhat dieu khien LEDC. Giu nguyen mau am V6.3.
struct note_t {
    bool on;
    unsigned ms;
};

static const note_t ring_notes[] = {
    {true, 1000}, {false, 130}, {true, 1000},
    {false, 130}, {true, 1400}, {false, 400}
};
static const note_t done_notes[] = {
    {true, 500}, {false, 120}, {true, 500},
    {false, 120}, {true, 1000}, {false, 450}
};

struct alarm_runtime_t {
    audio_state_t current = {};
    unsigned step = 0;
    unsigned active_hz = 0;
    unsigned rounds = 0;
    int active_volume = 0;
    bool finished = false;
    bool effect = false;
    bool effect_preview = false;
    int64_t deadline = 0;
    int64_t last_tick = -1000000;
};

// 0: yen lang, 1: chuong bao thuc, 2: het gio Focus.
static unsigned alert_mode(unsigned flags)
{
    if (flags & 1U) {
        return 1;
    }
    if (flags != 0) {
        return 2;
    }
    return 0;
}

static void play_tone(alarm_runtime_t &alarm, unsigned hz, int volume)
{
    if (hz != alarm.active_hz || volume != alarm.active_volume) {
        buzzer_tone(hz, volume);
        alarm.active_hz = hz;
        alarm.active_volume = volume;
    }
}

static const note_t *current_pattern(const alarm_runtime_t &alarm)
{
    if (alert_mode(alarm.current.flags) == 1) {
        return ring_notes;
    }
    return done_notes;
}

static void start_note(alarm_runtime_t &alarm, int64_t now)
{
    const note_t *notes = current_pattern(alarm);
    unsigned hz = 0;
    if (notes[alarm.step].on) {
        hz = alarm.current.alarm_hz;
    }
    play_tone(alarm, hz, alarm.current.alarm_volume);
    alarm.deadline = now + notes[alarm.step].ms * 1000LL;
}

static void process_audio_timeout(alarm_runtime_t &alarm, int64_t now)
{
    if (alarm.deadline == 0 || now < alarm.deadline) {
        return;
    }

    alarm.deadline = 0;
    if (alarm.current.flags != 0 && !alarm.finished) {
        bool ring = (alert_mode(alarm.current.flags) == 1);

        unsigned count = sizeof(done_notes) / sizeof(done_notes[0]);
        if (ring) {
            count = sizeof(ring_notes) / sizeof(ring_notes[0]);
        }

        alarm.step++;
        if (alarm.step >= count) {
            alarm.step = 0;
            if (!ring) {
                alarm.rounds++;
                if (alarm.rounds >= 3) alarm.finished = true;
            }
        }

        if (!alarm.finished) {
            start_note(alarm, now);
        } else {
            play_tone(alarm, 0, 0);
        }
    } else {
        alarm.effect = false;
        play_tone(alarm, 0, 0);
    }
}

static TickType_t alarm_wait_time(const alarm_runtime_t &alarm)
{
    if (alarm.deadline == 0) {
        return portMAX_DELAY;
    }

    int64_t left = alarm.deadline - esp_timer_get_time();
    if (left <= 0) {
        return 0;
    }

    TickType_t wait = pdMS_TO_TICKS((left + 999) / 1000);
    if (wait == 0) {
        wait = 1;
    }
    return wait;
}

static void handle_audio_state(alarm_runtime_t &alarm,
                               const audio_state_t &incoming)
{
    bool new_feedback = incoming.feedback_id != alarm.current.feedback_id;
    unsigned old_mode = alert_mode(alarm.current.flags);
    unsigned new_mode = alert_mode(incoming.flags);

    alarm.current = incoming;
    int64_t now = esp_timer_get_time();

    // Chuong bao thuc uu tien hon Focus. Focus uu tien hon am thao tac.
    if (old_mode != new_mode) {
        alarm.step = 0;
        alarm.rounds = 0;
        alarm.finished = false;
        alarm.effect = false;
        alarm.deadline = 0;
        play_tone(alarm, 0, 0);
        if (new_mode != 0) {
            start_note(alarm, now);
        }
        return;
    }

    if (new_mode != 0) {
        if (!alarm.finished) {
            const note_t *notes = current_pattern(alarm);
            unsigned hz = 0;
            if (notes[alarm.step].on) {
                hz = alarm.current.alarm_hz;
            }
            play_tone(alarm, hz, alarm.current.alarm_volume);
        }
        return;
    }

    if (!new_feedback) {
        if (alarm.effect) {
            if (alarm.effect_preview) {
                play_tone(alarm, alarm.current.alarm_hz, alarm.current.alarm_volume);
            } else {
                play_tone(alarm, alarm.active_hz, alarm.current.ui_volume);
            }
        }
        return;
    }

    bool turn = alarm.current.feedback == SOUND_TURN;
    bool preview = alarm.current.feedback == SOUND_ALARM_TEST;

    // Khong phat tieng xoay qua day / chong chong am dang phat.
    if (turn && (now - alarm.last_tick < 45000 ||
                 (alarm.effect && now < alarm.deadline))) {
        return;
    }
    if (turn) {
        alarm.last_tick = now;
    }

    unsigned ms = 42;
    unsigned hz = 1900;
    int volume = alarm.current.ui_volume;

    if (preview) {
        ms = 700;
        hz = alarm.current.alarm_hz;
        volume = alarm.current.alarm_volume;
    } else if (turn) {
        ms = 20;
        hz = 2700;
    }

    if (volume == 0) {
        alarm.effect = false;
        alarm.deadline = 0;
        play_tone(alarm, 0, 0);
        return;
    }

    play_tone(alarm, hz, volume);
    alarm.effect = true;
    alarm.effect_preview = preview;
    alarm.deadline = now + ms * 1000LL;
}

void alarm_task(void *)
{
    alarm_runtime_t alarm;

    for (;;) {
        process_audio_timeout(alarm, esp_timer_get_time());

        audio_state_t incoming = {};
        // Ngu den khi co lenh am thanh hoac den thoi diem chuyen not.
        if (app_alarm_receive(&incoming, alarm_wait_time(alarm))) {
            handle_audio_state(alarm, incoming);
        }
    }
}
