#pragma once
#include <cstdint>
struct network_state_t {
    char ap[33], ip[16], ssid[33], status[64];
    bool connected, scanning, connecting, ap_active, web_ready;
    char ap_password[17]; // local OLED only; never serialized to Web
    unsigned count;
    struct { char ssid[33]; int rssi; bool secured; } networks[16];
};
void network_task(void *);
bool network_prepare();
bool network_snapshot(network_state_t *);
bool network_scan();
bool network_connect(const char *ssid, const char *password);
