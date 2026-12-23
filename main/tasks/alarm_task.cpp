#include "tasks.hpp"
#include "app_events.hpp"
#include "buzzer.hpp"
#include "esp_timer.h"

// AlarmTask alone owns LEDC. Alert notes preempt UI sounds; changes never
// block AppTask. Latest-state mailbox coalesces bursts of encoder events.
struct note_t { bool on; unsigned ms; };
// Use the tested resonant frequency for both patterns. Distinguish by rhythm.
static constexpr note_t ring_notes[]={{true,1000},{false,130},{true,1000},{false,130},{true,1400},{false,400}};
static constexpr note_t done_notes[]={{true,500},{false,120},{true,500},{false,120},{true,1000},{false,450}};

void alarm_task(void *) {
    audio_state_t current{};
    unsigned step = 0, active_hz = 0, rounds = 0;
    int active_volume = 0;
    bool finished = false, effect = false, effect_preview = false;
    int64_t deadline = 0, last_tick = -1000000;
    auto tone = [&](unsigned hz, int volume) {
        if (hz != active_hz || volume != active_volume) {
            buzzer_tone(hz, volume); active_hz = hz; active_volume = volume;
        }
    };
    auto start_note = [&](int64_t now) {
        bool ring = (current.flags & 1U) != 0;
        const note_t *notes = ring ? ring_notes : done_notes;
        tone(notes[step].on ? current.alarm_hz : 0, current.alarm_volume);
        deadline = now + notes[step].ms*1000LL;
    };
    for (;;) {
        int64_t now = esp_timer_get_time();
        if (deadline && now >= deadline) {
            deadline = 0;
            if (current.flags && !finished) {
                const bool ring = current.flags & 1U;
                const unsigned count = ring ? sizeof ring_notes / sizeof *ring_notes : sizeof done_notes / sizeof *done_notes;
                if (++step >= count) { step = 0; if (!ring && ++rounds >= 3) finished = true; }
                if (!finished) start_note(now);
                else tone(0, 0);
            } else { effect = false; tone(0, 0); }
        }
        TickType_t wait = portMAX_DELAY;
        if (deadline) {
            const int64_t left = deadline - esp_timer_get_time();
            wait = left <= 0 ? 0 : pdMS_TO_TICKS((left + 999)/1000);
            if (!wait && left > 0) wait = 1;
        }
        audio_state_t incoming{};
        if (!app_alarm_receive(&incoming, wait)) continue;
        const bool new_feedback = incoming.feedback_id != current.feedback_id;
        // Ring supersedes focus. If ring ends while focus remains, play focus then.
        const unsigned old_mode = (current.flags & 1U) ? 1U : current.flags ? 2U : 0U;
        const unsigned new_mode = (incoming.flags & 1U) ? 1U : incoming.flags ? 2U : 0U;
        current = incoming;
        now = esp_timer_get_time();
        if (old_mode != new_mode) {
            step = 0; rounds = 0; finished = false; effect = false; deadline = 0;
            tone(0, 0);
            if (new_mode) start_note(now);
            continue;
        }
        if (new_mode) {
            if (!finished) { const note_t *notes=new_mode==1?ring_notes:done_notes; tone(notes[step].on?current.alarm_hz:0,current.alarm_volume); }
            continue; // no queued click after alert
        }
        if (!new_feedback) {
            if (effect) tone(effect_preview ? current.alarm_hz : active_hz, effect_preview ? current.alarm_volume : current.ui_volume);
            continue;
        }
        const bool turn = current.feedback == SOUND_TURN;
        const bool preview = current.feedback == SOUND_ALARM_TEST;
        if (turn && (now - last_tick < 45000 || (effect && now < deadline))) continue;
        if (turn) last_tick = now;
        const unsigned ms = preview ? 700U : turn ? 20U : 42U;
        const int volume = preview ? current.alarm_volume : current.ui_volume;
        if (volume == 0) { effect = false; deadline = 0; tone(0, 0); continue; }
        tone(preview ? current.alarm_hz : turn ? 2700 : 1900, volume);
        effect = true; effect_preview = preview; deadline = now + ms*1000LL;
    }
}
