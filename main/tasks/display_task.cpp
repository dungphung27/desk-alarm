#include "tasks.hpp"
#include "app_events.hpp"
#include "alarm_schedule.hpp"
#include "graphics.hpp"
#include "alert_view.hpp"
#include "esp_timer.h"
#include "oled.hpp"
#include "wifi_service.hpp"
#include "ota_gate.hpp"
#include <stdio.h>
#include <algorithm>
#include <stdlib.h>
#include <string.h>

// DisplayTask is the sole owner of the graphics framebuffer.
static void render(const state_t *s)
{
    char line[32];
    gfx_clear();
    const char *names[] = {"CLK", "ALM", "FOC", "ENV", "NET", "SET"};
    for (int i = 0; i < TAB_COUNT; i++) {
        const int x = i * 21;
        const int width = i == TAB_COUNT-1 ? 23 : 20;
        const bool selected = s->tab == static_cast<tab_t>(i);
        if (selected) gfx_rect(x, 0, width, 8, true);
        gfx_text(x + (width-17)/2, 0, names[i], 1, !selected);
    }
    gfx_rect(0, 8, 128, 1, true);
    if (s->edit) {
        snprintf(line,sizeof line,"A%d %s",s->alarm_selected+1,s->edit==1?"SET HOUR":s->edit==2?"SET MIN":"ENABLE");
        gfx_center(15,line,1);
        if (s->edit == 3) snprintf(line, sizeof line, "%s", s->draft_enabled ? "ON" : "OFF");
        else snprintf(line, sizeof line, "%02d", s->edit == 1 ? s->draft_h : s->draft_m);
        gfx_center(27, line, 3);
        gfx_center(54, "PUSH OK  BTN BACK", 1);
    } else if (s->tab == TAB_CLOCK) {
        // CLOCK: calendar and alarm remain visible; focus only while running.
        const bool running = s->focus == FOCUS_RUNNING;
        const int time_y = running ? 10 : 12;
        snprintf(line, sizeof line, "%02u:%02u", s->seconds/3600, (s->seconds/60)%60);
        gfx_text(6, time_y, s->clock_valid ? line : "--:--", 3, true);
        snprintf(line, sizeof line, "%02u", s->seconds%60);
        gfx_text(103, time_y+4, s->clock_valid ? line : "--", 2, true);
        if (s->date) {
            snprintf(line, sizeof line, "%02u/%02u/%04u", s->date%100, (s->date/100)%100, s->date/10000);
        } else {
            snprintf(line, sizeof line, "--/--/----");
        }
        gfx_center(running ? 33 : 38, line, running ? 1 : 2);
        int next=next_alarm_slot(*s);
        if(s->snooze)snprintf(line,sizeof line,"ALARM SNOOZED");
        else if(next>=0)snprintf(line,sizeof line,"AL%d %02d:%02d ON",next+1,s->alarms[next].hour,s->alarms[next].minute);
        else snprintf(line,sizeof line,enabled_alarms(*s)?"ALARM TIME NOT SET":"NO ACTIVE ALARM");
        gfx_center(running ? 42 : 55, line, 1);
        if (running) {
            const int percent = s->total ? std::clamp(100*(s->total-s->remaining)/s->total,0,100) : 0;
            snprintf(line, sizeof line, "FOC %02d:%02d", s->remaining/60,s->remaining%60);
            gfx_text(0, 51, line, 1, true);
            snprintf(line,sizeof line,"%d%%",percent);
            gfx_text(128-((int)strlen(line)*6-1), 51, line, 1, true);
            gfx_border(0,59,128,5);
            gfx_rect(1,60,126*percent/100,3,true);
        }
    } else if (s->tab == TAB_ALARM) {
        int first=std::clamp(s->alarm_selected-1,0,ALARM_SLOTS-4);
        for(int row=0;row<4;++row){
            int i=first+row,y=11+10*row;const auto &a=s->alarms[i];
            bool selected=i==s->alarm_selected;
            if(selected)gfx_rect(0,y-1,128,9,true);
            if(a.present)snprintf(line,sizeof line,"A%d  %02d:%02d",i+1,a.hour,a.minute);
            else snprintf(line,sizeof line,"A%d  --:--",i+1);
            gfx_text(2,y,line,1,!selected);
            const char *status=!a.present?"EMPTY":(s->snooze_mask&alarm_bit(i))?"SNOOZE":a.enabled?"ON":"OFF";
            gfx_text(125-((int)strlen(status)*6-1),y,status,1,!selected);
        }
        gfx_center(55,s->alarms[s->alarm_selected].present?"PUSH ON/OFF HOLD EDIT":"PUSH TO ADD ALARM",1);
    } else if (s->tab == TAB_FOCUS) {
        snprintf(line, sizeof line, "%02d:%02d", s->remaining/60, s->remaining%60);
        gfx_center(16, line, 3);
        int percent = s->total ? 100*(s->total - s->remaining)/s->total : 0;
        if (percent < 0) percent = 0;
        if (percent > 100) percent = 100;
        gfx_border(3, 42, 93, 9);
        gfx_rect(5, 44, 89*percent/100, 5, true);
        snprintf(line, sizeof line, "%d%%", percent);
        gfx_text(101, 43, line, 1, true);
        gfx_center(55, s->focus == FOCUS_RUNNING ? "RUNNING / PAUSE" : s->focus == FOCUS_PAUSED ? "PAUSED / RESUME" : s->focus == FOCUS_DONE ? "DONE / RESTART" : "TURN MIN / START", 1);
    } else if (s->tab == TAB_WIFI) {
        network_state_t n{};
        if (!network_snapshot(&n) || !n.web_ready) {
            gfx_center(22, "WEB NOT READY", 1);
            gfx_center(44, "CHECK WIFI", 1);
        } else if (n.ap_active && (!n.connected || s->wifi_details)) {
            gfx_center(15, n.ap, 1);
            gfx_center(27, "192.168.4.1", 1);
            gfx_center(39, "WIFI PASSWORD", 1);
            gfx_center(51, n.ap_password, 1);
        } else if (n.connected) {
            gfx_center(15, "WEB SERVER / STA", 1);
            gfx_center(27, n.ip, 1);
            gfx_center(39, n.ap_active ? "AP 192.168.4.1" : "AP OFF", 1);
            gfx_center(51, n.ap_active ? "PUSH AP INFO" : "BTN NEXT TAB", 1);
        } else {
            gfx_center(22, "WIFI OFFLINE", 1);
            gfx_center(44, "WAIT FOR NETWORK", 1);
        }
    } else if (s->tab == TAB_SETTINGS) {
        const auto ota=ota_window();
        if (s->settings_item==4 && ota.open) {
            gfx_center(13,"OTA PIN / WEB",1);
            snprintf(line,sizeof line,"%08u",(unsigned)ota.code);
            gfx_center(25,line,2);
            snprintf(line,sizeof line,"EXPIRES %uS",ota.seconds);
            gfx_center(45,line,1);
            gfx_center(55,"PUSH TO LOCK",1);
        } else {
            const char *labels[] = {"FX VOL", "ALARM VOL", "ENC DIR","ALARM HZ","OTA UPDATE"};
            const int first=std::clamp(s->settings_item-1,0,2);
            for (int row=0;row<3;++row) {
                const int i=first+row, y=12+13*row;
                const bool selected=s->settings_item==i;
                if(selected)gfx_rect(0,y-1,128,11,true);
                gfx_text(3,y,labels[i],1,!selected);
                if(i<2)snprintf(line,sizeof line,"%d%%",i==0?s->ui_volume:s->alarm_volume);
                else if(i==2)snprintf(line,sizeof line,"%s",s->encoder_reversed?"REV":"NORM");
                else if(i==3)snprintf(line,sizeof line,"%d",s->alarm_hz);
                else snprintf(line,sizeof line,"%s",ota.available?"LOCK":"N/A");
                gfx_text(125-((int)strlen(line)*6-1),y,line,1,!selected);
            }
            gfx_center(55,s->settings_edit?"TURN VALUE / PUSH OK":
                       s->settings_item==2?"PUSH TO FLIP":
                       s->settings_item==4?(s->focus==FOCUS_RUNNING?"PAUSE FOCUS FIRST":"PUSH TO UNLOCK"):
                       "TURN SELECT / PUSH",1);
        }
    } else {
        gfx_text(4, 17, "TEMP", 1, true);
        gfx_text(4, 36, "HUM", 1, true);
        if (s->env_ok) {
            int t = abs(s->temp10);
            snprintf(line, sizeof line, "%s%d.%dC", s->temp10 < 0 ? "-" : "", t/10, t%10);
            gfx_text(43, 16, line, 2, true);
            snprintf(line, sizeof line, "%d.%d%%", s->hum10/10, s->hum10%10);
            gfx_text(43, 35, line, 2, true);
            gfx_center(55, "DHT22 LIVE", 1);
        } else {
            gfx_text(43, 16, "--.- C", 2, true);
            gfx_text(43, 35, "--.- %", 2, true);
            gfx_center(55, ENABLE_DHT22 ? "DHT22 NO DATA" : "DHT22 NOT READY", 1);
        }
    }
}

void display_task(void *arg)
{
    (void)arg;
    state_t state{};
    if (!app_display_receive(&state)) return;
    int64_t animation_start = esp_timer_get_time();
    uint8_t previous[OLED_BUFFER_SIZE]{};
    bool first = true;
    for (;;) {
        const int mode = state.ring ? 1 : state.focus_alert ? 2 : 0;
        if (mode) {
            const uint32_t frame = static_cast<uint32_t>((esp_timer_get_time() - animation_start) / (ALERT_FRAME_MS * 1000LL));
            render_alert(state, frame);
        } else {
            const auto ota=ota_window();
            if (ota.busy) {
                gfx_clear(); gfx_center(4,"UPDATING FIRMWARE",1);
                char percent[8]; snprintf(percent,sizeof percent,"%u%%",ota.progress);
                gfx_center(17,percent,3);
                gfx_border(3,43,122,9);gfx_rect(5,45,118*ota.progress/100,5,true);
                gfx_center(56,"KEEP POWER ON",1);
            } else render(&state);
        }
        if (first || memcmp(previous,gfx_buffer(),sizeof previous)!=0) {
            oled_flush(gfx_buffer());
            memcpy(previous,gfx_buffer(),sizeof previous);
            first=false;
        }
        // Wait indefinitely when idle; wake on new snapshots or animation timeout.
        const TickType_t timeout = mode ? pdMS_TO_TICKS(ALERT_FRAME_MS) : portMAX_DELAY;
        if (app_display_receive(&state, timeout)) {
            const int next = state.ring ? 1 : state.focus_alert ? 2 : 0;
            if (next != mode) animation_start = esp_timer_get_time();
        }
    }
}
