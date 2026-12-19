#include "wifi_service.hpp"
#include "web_server.hpp"
#include "app_config.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include <atomic>
#include <cstdio>
#include <cstring>

namespace {
constexpr char TAG[] = "CLOCK_NET";
struct Credentials { char ssid[33]; char password[65]; };
struct Request { bool scan; Credentials creds; };
QueueHandle_t requests{}, snapshots{};
constexpr char key[] = "27092005";
std::atomic<bool> got_ip{false};
network_state_t state{};
esp_netif_t *sta{};
nvs_handle_t store{};
Credentials saved{}, active{};
bool candidate = false;
int64_t attempt_at = 0, retry_at = 0;

int64_t ms() { return esp_timer_get_time()/1000; }
void publish() { xQueueOverwrite(snapshots, &state); }
void status(const char *s) { snprintf(state.status, sizeof(state.status), "%s", s); publish(); }
void event_cb(void *, esp_event_base_t base, int32_t id, void *) {
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) got_ip.store(true);
    if ((base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) || (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP)) got_ip.store(false);
}
bool set_ap(bool on) {
    if (state.ap_active == on) return true;
    if (esp_wifi_set_mode(on ? WIFI_MODE_APSTA : WIFI_MODE_STA) != ESP_OK) return false;
    state.ap_active = on; return true;
}
bool save_credentials() {
    return nvs_set_blob(store, "wifi", &active, sizeof(active)) == ESP_OK && nvs_commit(store) == ESP_OK;
}
void attempt(const Credentials &c, bool is_candidate) {
    esp_wifi_disconnect();
    got_ip.store(false);
    active = c; candidate = is_candidate;
    state.connected = false; state.ip[0] = '\0';
    snprintf(state.ssid, sizeof(state.ssid), "%s", c.ssid);
    wifi_config_t cfg{};
    memcpy(cfg.sta.ssid, c.ssid, strlen(c.ssid));
    memcpy(cfg.sta.password, c.password, strlen(c.password));
    cfg.sta.threshold.authmode = c.password[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    attempt_at = ms();
    state.connecting = esp_wifi_set_config(WIFI_IF_STA, &cfg) == ESP_OK && esp_wifi_connect() == ESP_OK;
    if (!state.connecting) { candidate = false; retry_at = ms()+WEB_RETRY_MS; status("Connection could not start"); }
    else status("Connecting to router...");
}
void scan() {
    if (state.connecting) { status("Wait for connection attempt before scanning"); return; }
    state.scanning = true; state.count = 0; status("Scanning Wi-Fi...");
    if (esp_wifi_scan_start(nullptr, true) == ESP_OK) {
        wifi_ap_record_t records[16]{};
        uint16_t count = 16;
        if (esp_wifi_scan_get_ap_records(&count, records) == ESP_OK) {
            for (unsigned i=0; i<count; ++i) {
                if (!records[i].ssid[0]) continue;
                auto &n=state.networks[state.count++];
                snprintf(n.ssid, sizeof(n.ssid), "%.32s", reinterpret_cast<const char *>(records[i].ssid));
                n.rssi=records[i].rssi; n.secured=records[i].authmode != WIFI_AUTH_OPEN;
            }
        } else esp_wifi_clear_ap_list();
        state.scanning=false; status("Scan complete");
    } else { state.scanning=false; status("Scan failed; try again"); }
}
bool init() {
    // Never erase NVS automatically; preserve unrelated firmware settings.
    if (nvs_flash_init()!=ESP_OK || nvs_open("clockweb", NVS_READWRITE, &store)!=ESP_OK) return false;
    size_t size=sizeof(saved);
    if (nvs_get_blob(store,"wifi",&saved,&size)!=ESP_OK || size!=sizeof(saved)) saved={};
    saved.ssid[32]=0; saved.password[64]=0;
    if (esp_netif_init()!=ESP_OK || esp_event_loop_create_default()!=ESP_OK) return false;
    sta=esp_netif_create_default_wifi_sta();
    auto ap=esp_netif_create_default_wifi_ap();
    if (!sta || !ap) return false;
    wifi_init_config_t config=WIFI_INIT_CONFIG_DEFAULT();
    if (esp_wifi_init(&config)!=ESP_OK || esp_wifi_set_storage(WIFI_STORAGE_RAM)!=ESP_OK) return false;
    if (esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, event_cb, nullptr)!=ESP_OK || esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, event_cb, nullptr)!=ESP_OK) return false;
    // Start in STA mode; AP is not open temporarily.
    if (esp_wifi_set_mode(WIFI_MODE_STA)!=ESP_OK || esp_wifi_start()!=ESP_OK) return false;
    uint8_t mac[6]{};
    if (esp_wifi_get_mac(WIFI_IF_STA,mac)!=ESP_OK) return false;
    snprintf(state.ap,sizeof(state.ap),"SMART_CLOCK_%02X%02X",mac[4],mac[5]);
    // Configure protected AP before enabling the interface. esp_wifi_set_config requires enabled interface,
    // so stop driver first to prevent any temporary unsecured AP advertisement.
    if (esp_wifi_stop()!=ESP_OK || esp_wifi_set_mode(WIFI_MODE_APSTA)!=ESP_OK) return false;
    wifi_config_t cfg{};
    memcpy(cfg.ap.ssid,state.ap,strlen(state.ap)); cfg.ap.ssid_len=strlen(state.ap);
    memcpy(cfg.ap.password,key,strlen(key)); cfg.ap.authmode=WIFI_AUTH_WPA2_PSK;
    cfg.ap.channel=1; cfg.ap.max_connection=3;
    if (esp_wifi_set_config(WIFI_IF_AP,&cfg)!=ESP_OK || esp_wifi_start()!=ESP_OK) return false;
    state.ap_active=true;
    ESP_LOGI(TAG,"AP SSID: %s | IP: http://192.168.4.1",state.ap);
    snprintf(state.ap_password,sizeof(state.ap_password),"%s",key);
    ESP_LOGI(TAG,"AP password is available on OLED WIFI tab");
    status("Connect to clock Wi-Fi or configure router");
    return true;
}
}
bool network_prepare() {
    requests=xQueueCreate(4,sizeof(Request)); snapshots=xQueueCreate(1,sizeof(network_state_t));
    return requests && snapshots;
}
bool network_snapshot(network_state_t *s) { return snapshots && xQueuePeek(snapshots,s,0)==pdTRUE; }
bool network_scan() { Request r{}; r.scan=true; return requests && xQueueSend(requests,&r,0)==pdTRUE; }
bool network_connect(const char *ssid,const char *password) {
    if (!ssid || !password || strlen(ssid)<1 || strlen(ssid)>32 || strlen(password)>63 || (strlen(password)>0 && strlen(password)<8)) return false;
    Request r{}; snprintf(r.creds.ssid,sizeof(r.creds.ssid),"%s",ssid); snprintf(r.creds.password,sizeof(r.creds.password),"%s",password);
    return requests && xQueueSend(requests,&r,0)==pdTRUE;
}
void network_task(void *) {
    if (!requests || !snapshots || !init() || !web_server_start()) {
        ESP_LOGE(TAG,"Network init failed; offline clock continues. Check NVS/heap."); vTaskDelete(nullptr); return;
    }
    state.web_ready=true; publish();
    if (saved.ssid[0]) attempt(saved,false);
    int64_t next_push=0, ap_off_at=0;
    for (;;) {
        Request r{};
        if (xQueueReceive(requests,&r,pdMS_TO_TICKS(200))==pdTRUE) {
            if (r.scan) scan(); else { set_ap(true); attempt(r.creds,true); }
        }
        auto now=ms();
        if (got_ip.load() && !state.connected) {
            esp_netif_ip_info_t info{};
            wifi_ap_record_t linked{};
            if (esp_wifi_sta_get_ap_info(&linked)==ESP_OK && strncmp(reinterpret_cast<const char *>(linked.ssid),active.ssid,32)==0 && esp_netif_get_ip_info(sta,&info)==ESP_OK && info.ip.addr) {
                snprintf(state.ip,sizeof(state.ip),IPSTR,IP2STR(&info.ip));
                state.connected=true; state.connecting=false;
                bool persisted=true;
                if (candidate) { persisted=save_credentials(); if(persisted) saved=active; candidate=false; }
                status(persisted ? "Router connected" : "Connected; NVS save failed");
                ESP_LOGI(TAG,"STA IP: http://%s",state.ip); ap_off_at=now+30000;
            }
        } else if (!got_ip.load() && state.connected) {
            state.connected=false; state.ip[0]=0; set_ap(true); retry_at=now+WEB_RETRY_MS; status("Router lost; local AP available");
        }
        if (state.connecting && now-attempt_at>=WEB_CONNECT_TIMEOUT_MS) {
            esp_wifi_disconnect(); state.connecting=false; candidate=false; retry_at=now+WEB_RETRY_MS; status("Connection timeout; check password");
        }
        if (!state.connected && !state.connecting && saved.ssid[0] && now>=retry_at) attempt(saved,false);
        if (!WEB_KEEP_AP && state.connected && state.ap_active && ap_off_at && now>=ap_off_at) { set_ap(false); publish(); }
        if (now>=next_push) { web_server_tick(); next_push=now+1000; }
    }
}
