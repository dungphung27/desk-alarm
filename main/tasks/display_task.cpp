#include "tasks.hpp"
#include "app_events.hpp"
#include "graphics.hpp"
#include "alert_view.hpp"
#include "esp_timer.h"
#include "oled.hpp"
#include "wifi_service.hpp"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// DisplayTask is the sole owner of the graphics framebuffer.
static void render(const state_t *s)
{
    char line[32];
    gfx_clear();
    const char *names[] = {"CLOCK", "FOCUS", "ENV", "WIFI"};
    const int xs[] = {0, 36, 72, 96};
    const int widths[] = {35, 35, 23, 32};
    for (int i = 0; i < TAB_COUNT; i++) {
        bool selected = s->tab == static_cast<tab_t>(i);
        if (selected) gfx_rect(xs[i], 0, widths[i], 10, true);
        gfx_text(xs[i] + (widths[i] - (int)strlen(names[i])*6 + 1)/2, 1, names[i], 1, !selected);
    }
    gfx_rect(0, 11, 128, 1, true);
    if (s->edit) {
        gfx_center(15, s->edit == 1 ? "SET HOUR" : s->edit == 2 ? "SET MIN" : "ALARM ENABLE", 1);
        if (s->edit == 3) snprintf(line, sizeof line, "%s", s->draft_enabled ? "ON" : "OFF");
        else snprintf(line, sizeof line, "%02d", s->edit == 1 ? s->draft_h : s->draft_m);
        gfx_center(27, line, 3);
        gfx_center(54, "PUSH OK  BTN BACK", 1);
    } else if (s->tab == TAB_CLOCK) {
        snprintf(line, sizeof line, "%02u:%02u:%02u", s->seconds/3600, (s->seconds/60)%60, s->seconds%60);
        gfx_center(17, s->clock_valid ? line : "--:--:--", 2);
        snprintf(line, sizeof line, "ALARM %02d:%02d %s", s->alarm_h, s->alarm_m, s->enabled ? "ON" : "OFF");
        gfx_center(42, line, 1);
        gfx_center(54, s->snooze ? "SNOOZE" : !s->clock_valid ? "SYNC TIME ON WEB" : s->rtc_ok ? "RTC / SET ALARM" : "HOLD / SYNC WEB", 1);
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
    oled_flush(gfx_buffer());
}

void display_task(void *arg)
{
    (void)arg;
    state_t state{};
    if (!app_display_receive(&state)) return;
    int64_t animation_start = esp_timer_get_time();
    for (;;) {
        const int mode = state.ring ? 1 : state.focus_alert ? 2 : 0;
        if (mode) {
            const uint32_t frame = static_cast<uint32_t>((esp_timer_get_time() - animation_start) / (ALERT_FRAME_MS * 1000LL));
            render_alert(state, frame);
            oled_flush(gfx_buffer());
        } else {
            render(&state);
        }
        // Wait indefinitely when idle; wake on new snapshots or animation timeout.
        const TickType_t timeout = mode ? pdMS_TO_TICKS(ALERT_FRAME_MS) : portMAX_DELAY;
        if (app_display_receive(&state, timeout)) {
            const int next = state.ring ? 1 : state.focus_alert ? 2 : 0;
            if (next != mode) animation_start = esp_timer_get_time();
        }
    }
}
