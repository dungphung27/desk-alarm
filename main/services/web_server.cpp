#include "web_server.hpp"
#include "calendar.hpp"
#include "alarm_schedule.hpp"
#include "ota_gate.hpp"
#include "ota_service.hpp"
#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "wifi_service.hpp"
#include "app_events.hpp"
#include "esp_http_server.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "cJSON.h"
#include "sdkconfig.h"
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cstdio>

extern const char index_html[] asm("_binary_index_html_start");
extern const char style_css[] asm("_binary_style_css_start");
extern const char app_js[] asm("_binary_app_js_start");
namespace {
httpd_handle_t server{};
constexpr char TAG[]="CLOCK_WEB";
void headers(httpd_req_t *r) { httpd_resp_set_hdr(r,"Cache-Control","no-store"); httpd_resp_set_hdr(r,"X-Content-Type-Options","nosniff"); }
esp_err_t reply(httpd_req_t *r,const char *status,const char *body) {
    headers(r); httpd_resp_set_status(r,status); httpd_resp_set_type(r,"application/json"); return httpd_resp_sendstr(r,body);
}
esp_err_t asset(httpd_req_t *r) {
    headers(r);
    if (strcmp(r->uri,"/style.css")==0) { httpd_resp_set_type(r,"text/css"); return httpd_resp_sendstr(r,style_css); }
    if (strcmp(r->uri,"/app.js")==0) { httpd_resp_set_type(r,"application/javascript"); return httpd_resp_sendstr(r,app_js); }
    httpd_resp_set_type(r,"text/html; charset=utf-8"); return httpd_resp_sendstr(r,index_html);
}
char *state_json() {
    state_t s{}; if (!app_state_snapshot(&s)) return nullptr;
    cJSON *j=cJSON_CreateObject(); if(!j) return nullptr;
    cJSON_AddBoolToObject(j,"clock_valid",s.clock_valid); cJSON_AddBoolToObject(j,"rtc_ok",s.rtc_ok);
    cJSON_AddNumberToObject(j,"seconds",s.seconds); cJSON_AddNumberToObject(j,"date",s.date); cJSON_AddNumberToObject(j,"tab",s.tab);
    cJSON_AddNumberToObject(j,"alarm_h",s.alarms[0].hour); cJSON_AddNumberToObject(j,"alarm_m",s.alarms[0].minute);
    cJSON_AddBoolToObject(j,"enabled",s.alarms[0].enabled);
    cJSON_AddNumberToObject(j,"next_alarm",next_alarm_slot(s)+1);
    cJSON_AddNumberToObject(j,"alarm_count",enabled_alarms(s));
    cJSON_AddNumberToObject(j,"ring_mask",s.ring_mask);cJSON_AddNumberToObject(j,"snooze_mask",s.snooze_mask);
    cJSON *list=cJSON_AddArrayToObject(j,"alarms");
    if(list) for(int i=0;i<ALARM_SLOTS;++i){
        auto *item=cJSON_CreateObject();if(!item)break;const auto &a=s.alarms[i];
        cJSON_AddNumberToObject(item,"slot",i+1);cJSON_AddNumberToObject(item,"hour",a.hour);cJSON_AddNumberToObject(item,"minute",a.minute);
        cJSON_AddBoolToObject(item,"enabled",a.enabled);cJSON_AddBoolToObject(item,"present",a.present);
        cJSON_AddItemToArray(list,item);
    } cJSON_AddBoolToObject(j,"ring",s.ring); cJSON_AddBoolToObject(j,"snooze",s.snooze);
    cJSON_AddNumberToObject(j,"focus_min",s.focus_min); cJSON_AddNumberToObject(j,"remaining",s.remaining); cJSON_AddNumberToObject(j,"total",s.total);
    cJSON_AddNumberToObject(j,"focus",s.focus); cJSON_AddBoolToObject(j,"focus_alert",s.focus_alert);
    cJSON_AddNumberToObject(j,"ui_volume",s.ui_volume);
    cJSON_AddNumberToObject(j,"alarm_volume",s.alarm_volume);
    cJSON_AddNumberToObject(j,"alarm_hz",s.alarm_hz);
    const auto ota=ota_window();
    cJSON_AddBoolToObject(j,"ota_available",ota.available); cJSON_AddBoolToObject(j,"ota_open",ota.open);
    cJSON_AddNumberToObject(j,"ota_seconds",ota.seconds); cJSON_AddNumberToObject(j,"ota_max",ota.capacity);
    cJSON_AddBoolToObject(j,"ota_busy",ota.busy);
    cJSON_AddStringToObject(j,"firmware",esp_app_get_description()->version);
    const auto *slot=esp_ota_get_running_partition();
    cJSON_AddStringToObject(j,"firmware_slot",slot?slot->label:"--");
    cJSON_AddBoolToObject(j,"encoder_reversed",s.encoder_reversed);
    cJSON_AddBoolToObject(j,"env_ok",s.env_ok);
    if(s.env_ok) { cJSON_AddNumberToObject(j,"temp",s.temp10/10.0); cJSON_AddNumberToObject(j,"hum",s.hum10/10.0); }
    else { cJSON_AddNullToObject(j,"temp"); cJSON_AddNullToObject(j,"hum"); }
    char *out=cJSON_PrintUnformatted(j); cJSON_Delete(j); return out;
}
esp_err_t state_get(httpd_req_t *r) {
    char *j=state_json(); if(!j) return reply(r,"503 Service Unavailable","{\"error\":\"Clock not ready\"}");
    esp_err_t e=reply(r,"200 OK",j); cJSON_free(j); return e;
}
esp_err_t net_get(httpd_req_t *r) {
    network_state_t s{}; if(!network_snapshot(&s)) return reply(r,"503 Service Unavailable","{\"error\":\"Network not ready\"}");
    cJSON *j=cJSON_CreateObject(); if(!j) return ESP_FAIL;
    cJSON_AddStringToObject(j,"ap",s.ap); cJSON_AddStringToObject(j,"ip",s.ip); cJSON_AddStringToObject(j,"ssid",s.ssid); cJSON_AddStringToObject(j,"status",s.status);
    cJSON_AddBoolToObject(j,"connected",s.connected); cJSON_AddBoolToObject(j,"connecting",s.connecting); cJSON_AddBoolToObject(j,"scanning",s.scanning); cJSON_AddBoolToObject(j,"ap_active",s.ap_active);
    cJSON *arr=cJSON_AddArrayToObject(j,"networks");
    if(arr) for(unsigned i=0;i<s.count && i<16;i++) { auto *n=cJSON_CreateObject(); if(!n) break; cJSON_AddStringToObject(n,"ssid",s.networks[i].ssid); cJSON_AddNumberToObject(n,"rssi",s.networks[i].rssi); cJSON_AddBoolToObject(n,"secured",s.networks[i].secured); cJSON_AddItemToArray(arr,n); }
    char *out=cJSON_PrintUnformatted(j); cJSON_Delete(j); if(!out) return ESP_FAIL;
    esp_err_t e=reply(r,"200 OK",out); cJSON_free(out); return e;
}
cJSON *body(httpd_req_t *r) {
    // Require JSON; cross-site HTML forms cannot issue these commands.
    char type[64]{};
    if (httpd_req_get_hdr_value_str(r,"Content-Type",type,sizeof(type))!=ESP_OK ||
        (strcmp(type,"application/json")!=0 && strncmp(type,"application/json;",17)!=0)) return nullptr;
    char buf[512]{};
    if(r->content_len==0 || r->content_len>=sizeof(buf)) return nullptr;
    size_t read=0; while(read<r->content_len) { int n=httpd_req_recv(r,buf+read,r->content_len-read); if(n<=0) return nullptr; read+=n; }
    return cJSON_ParseWithOpts(buf,nullptr,true);
}
bool integer(cJSON *j,const char *name,int lo,int hi,int &out) {
    const auto *x=cJSON_GetObjectItemCaseSensitive(j,name);
    if(!cJSON_IsNumber(x) || !std::isfinite(x->valuedouble) || x->valuedouble<lo || x->valuedouble>hi || std::floor(x->valuedouble)!=x->valuedouble) return false;
    out=static_cast<int>(x->valuedouble); return true;
}
esp_err_t queued(httpd_req_t *r,bool ok) { return ok?reply(r,"202 Accepted","{\"queued\":true}"):reply(r,"503 Service Unavailable","{\"error\":\"Queue busy\"}"); }
esp_err_t command(httpd_req_t *r) {
    auto *j=body(r); if(!j) { reply(r,"400 Bad Request","{\"error\":\"Invalid JSON or body too large\"}"); return ESP_FAIL; }
    const auto *x=cJSON_GetObjectItemCaseSensitive(j,"action");
    const char *a=cJSON_IsString(x)?x->valuestring:"";
    int h=0,m=0,en=0,slot=0; bool valid=true,ok=false;
    if(!strcmp(a,"alarm_set")) { valid=integer(j,"hour",0,23,h)&&integer(j,"minute",0,59,m)&&integer(j,"enabled",0,1,en); if(valid)ok=app_web_send(WEB_ALARM_SET,h,m,en); }
    else if(!strcmp(a,"alarm_slot_set")) {valid=integer(j,"slot",1,ALARM_SLOTS,slot)&&integer(j,"hour",0,23,h)&&integer(j,"minute",0,59,m)&&integer(j,"enabled",0,1,en);if(valid)ok=app_web_send(WEB_ALARM_SLOT_SET,slot-1,h,m,en);}
    else if(!strcmp(a,"alarm_slot_toggle")) {valid=integer(j,"slot",1,ALARM_SLOTS,slot)&&integer(j,"enabled",0,1,en);if(valid)ok=app_web_send(WEB_ALARM_SLOT_TOGGLE,slot-1,en);}
    else if(!strcmp(a,"alarm_slot_delete")) {valid=integer(j,"slot",1,ALARM_SLOTS,slot);if(valid)ok=app_web_send(WEB_ALARM_SLOT_DELETE,slot-1);}
    else if(!strcmp(a,"alarm_stop")) ok=app_web_send(WEB_ALARM_STOP);
    else if(!strcmp(a,"alarm_snooze")) ok=app_web_send(WEB_ALARM_SNOOZE);
    else if(!strcmp(a,"focus_set")) { valid=integer(j,"minutes",1,120,m); if(valid) { state_t s{}; if(app_state_snapshot(&s)&&(s.focus==FOCUS_RUNNING||s.focus==FOCUS_PAUSED)) { cJSON_Delete(j); return reply(r,"409 Conflict","{\"error\":\"Reset focus before changing duration\"}"); } ok=app_web_send(WEB_FOCUS_SET,m); } }
    else if(!strcmp(a,"focus_start")) ok=app_web_send(WEB_FOCUS_START);
    else if(!strcmp(a,"focus_pause")) ok=app_web_send(WEB_FOCUS_PAUSE);
    else if(!strcmp(a,"focus_reset")) ok=app_web_send(WEB_FOCUS_RESET);
    else if(!strcmp(a,"focus_ack")) ok=app_web_send(WEB_FOCUS_ACK);
    else if(!strcmp(a,"settings_set")) { valid=integer(j,"ui_volume",0,100,h)&&integer(j,"alarm_volume",0,100,m)&&integer(j,"reversed",0,1,en); if(valid)ok=app_web_send(WEB_SETTINGS_SET,h,m,en); }
    else if(!strcmp(a,"alarm_hz_set")) { valid=integer(j,"hz",ALARM_HZ_MIN,ALARM_HZ_MAX,h); if(valid)ok=app_web_send(WEB_ALARM_HZ_SET,h); }
    else if(!strcmp(a,"sound_test")) { valid=integer(j,"alarm",0,1,en); if(valid)ok=app_web_send(WEB_SOUND_TEST,en); }
    else if(!strcmp(a,"clock_set")) { valid=integer(j,"seconds",0,86399,m)&&integer(j,"date",20000101,20991231,h)&&calendar::day_index(h)>=0; if(valid)ok=app_web_send(WEB_CLOCK_SET,m,h); }
    else valid=false;
    cJSON_Delete(j); return valid?queued(r,ok):reply(r,"400 Bad Request","{\"error\":\"Invalid command\"}");
}
esp_err_t scan_post(httpd_req_t *r) {
    auto *j=body(r); if(!j) return ESP_FAIL; cJSON_Delete(j);
    network_state_t s{}; if(network_snapshot(&s)&&(s.connecting||s.scanning)) return reply(r,"409 Conflict","{\"error\":\"Network busy\"}");
    return queued(r,network_scan());
}
esp_err_t connect_post(httpd_req_t *r) {
    auto *j=body(r); if(!j) { reply(r,"400 Bad Request","{\"error\":\"Invalid JSON\"}"); return ESP_FAIL; }
    const auto *s=cJSON_GetObjectItemCaseSensitive(j,"ssid"), *p=cJSON_GetObjectItemCaseSensitive(j,"password");
    bool valid=cJSON_IsString(s)&&cJSON_IsString(p)&&strlen(s->valuestring)>=1&&strlen(s->valuestring)<=32&&strlen(p->valuestring)<=63&&(!p->valuestring[0]||strlen(p->valuestring)>=8);
    bool ok=valid&&network_connect(s->valuestring,p->valuestring); cJSON_Delete(j);
    return valid?queued(r,ok):reply(r,"400 Bad Request","{\"error\":\"SSID 1-32 bytes; password empty or 8-63 bytes\"}");
}
#if CONFIG_HTTPD_WS_SUPPORT
std::atomic<bool> push_pending{false};
// Public on trusted LAN. Commands use JSON REST; WS only publishes state.
esp_err_t ws(httpd_req_t *r) {
    if(r->method==HTTP_GET) return ESP_OK;
    return ESP_FAIL; // no application messages accepted from WebSocket clients
}
void push(void *) {
    int fds[8]{}; size_t count=8;
    if(httpd_get_client_list(server,&count,fds)==ESP_OK) {
        char *j=state_json();
        if(j) { httpd_ws_frame_t f{}; f.type=HTTPD_WS_TYPE_TEXT; f.payload=reinterpret_cast<uint8_t *>(j); f.len=strlen(j);
            for(size_t i=0;i<count;i++) if(httpd_ws_get_fd_info(server,fds[i])==HTTPD_WS_CLIENT_WEBSOCKET) {
                if(httpd_ws_send_frame_async(server,fds[i],&f)!=ESP_OK) httpd_sess_trigger_close(server,fds[i]);
            }
            cJSON_free(j);
        }
    }
    push_pending.store(false);
}
#endif
bool route(const char *path,httpd_method_t method,esp_err_t(*handler)(httpd_req_t *),bool socket=false) {
    httpd_uri_t uri{}; uri.uri=path; uri.method=method; uri.handler=handler;
#if CONFIG_HTTPD_WS_SUPPORT
    uri.is_websocket=socket;
#else
    (void)socket;
#endif
    return httpd_register_uri_handler(server,&uri)==ESP_OK;
}
}
bool web_server_start() {
    httpd_config_t cfg=HTTPD_DEFAULT_CONFIG(); cfg.task_priority=3; cfg.max_uri_handlers=14; cfg.max_open_sockets=4; cfg.lru_purge_enable=true; cfg.stack_size=8192; cfg.recv_wait_timeout=3; cfg.send_wait_timeout=2;
    if(httpd_start(&server,&cfg)!=ESP_OK) return false;
    bool ok=route("/",HTTP_GET,asset)&&route("/style.css",HTTP_GET,asset)&&route("/app.js",HTTP_GET,asset)&&route("/api/state",HTTP_GET,state_get)&&route("/api/command",HTTP_POST,command)&&route("/api/wifi",HTTP_GET,net_get)&&route("/api/wifi/scan",HTTP_POST,scan_post)&&route("/api/wifi/connect",HTTP_POST,connect_post)&&route("/api/ota",HTTP_POST,ota_upload);
#if CONFIG_HTTPD_WS_SUPPORT
    ok=ok&&route("/ws",HTTP_GET,ws,true);
#endif
    if(!ok) { httpd_stop(server); server=nullptr; return false; }
    ESP_LOGI(TAG,"HTTP ready; WebSocket config=%d", 
#if CONFIG_HTTPD_WS_SUPPORT
    1
#else
    0
#endif
    ); return true;
}
void web_server_tick() {
#if CONFIG_HTTPD_WS_SUPPORT
    if(server&&!push_pending.exchange(true)) if(httpd_queue_work(server,push,nullptr)!=ESP_OK)push_pending.store(false);
#endif
}
