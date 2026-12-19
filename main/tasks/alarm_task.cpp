#include "tasks.hpp"
#include "app_events.hpp"
#include "buzzer.hpp"
#include "esp_log.h"
struct note_t {unsigned hz,ms;};
static constexpr note_t ring_notes[]={{2200,180},{0,120},{2200,180},{0,120},{2200,300},{0,700}};
static constexpr note_t done_notes[]={{1047,150},{0,70},{1319,150},{0,70},{1568,150},{0,70},{2093,350},{0,1000}};
void alarm_task(void *arg) {
    (void)arg;unsigned flags=0,step=0;bool completed=false;
    for(;;) {
        unsigned incoming=0;
        if(!flags || completed) {
            buzzer_tone(0);
            if(!app_alarm_receive(&incoming))continue;
        } else {
            const bool ring=flags&1;const note_t *notes=ring?ring_notes:done_notes;
            unsigned count=ring?sizeof ring_notes/sizeof *ring_notes:sizeof done_notes/sizeof *done_notes;
            buzzer_tone(notes[step].hz);
            if(!app_alarm_receive(&incoming,pdMS_TO_TICKS(notes[step].ms))) {
                if(++step>=count){step=0;completed=!ring;}continue;
            }
        }
        if(incoming!=flags){flags=incoming;step=0;completed=false;buzzer_tone(0);ESP_LOGI("ALARM","flags=%u buzzer=%s",flags,ENABLE_BUZZER?"enabled":"disabled for PCB safety");}
    }
}
