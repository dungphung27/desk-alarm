#include "ota_service.hpp"
#include "ota_gate.hpp"
#include "app_events.hpp"
#include "esp_ota_ops.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_partition.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <cstdio>
#include <new>

namespace {
constexpr char TAG[]="CLOCK_OTA";
OtaGate gate;
SemaphoreHandle_t guard{};
const esp_partition_t *target{};
uint64_t ms(){return static_cast<uint64_t>(esp_timer_get_time()/1000);}
struct Lock {
    Lock(){xSemaphoreTake(guard,portMAX_DELAY);}
    ~Lock(){xSemaphoreGive(guard);}
};
void fail_gate(){Lock lock;gate.finish_failure();}
void progress(unsigned p){Lock lock;gate.set_progress(p);}
bool auth(uint32_t pin){ if(!guard||!target)return false;Lock lock;return gate.begin(ms(),pin); }
esp_err_t reply(httpd_req_t *r,const char *status,const char *body) {
    httpd_resp_set_status(r,status);httpd_resp_set_type(r,"application/json");
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    httpd_resp_set_hdr(r,"Connection","close");
    return httpd_resp_sendstr(r,body);
}
esp_err_t reject(httpd_req_t *r,const char *status,const char *body) {
    reply(r,status,body);return ESP_FAIL; // close session; never leave unread file on keep-alive
}
esp_err_t failed(httpd_req_t *r,const char *status,const char *body) {
    fail_gate();return reject(r,status,body);
}
void reboot_task(void*){vTaskDelay(pdMS_TO_TICKS(1800));esp_restart();}
constexpr size_t header_size=sizeof(esp_image_header_t)+sizeof(esp_image_segment_header_t)+sizeof(esp_app_desc_t);
constexpr size_t chunk=4096;
static_assert(header_size<=chunk,"OTA header must fit receive buffer");
bool compatible(const uint8_t *buf) {
    esp_image_header_t header{};
    esp_app_desc_t desc{};
    std::memcpy(&header,buf,sizeof header);
    std::memcpy(&desc,buf+sizeof(header)+sizeof(esp_image_segment_header_t),sizeof desc);
    // Refuse pre-OTA Smart Clock builds even if their project name matches.
    char version[sizeof(desc.version)+1]{};
    std::memcpy(version,desc.version,sizeof desc.version);
    int major=0,minor=0;
    const bool ota_version=std::sscanf(version,"%d.%d",&major,&minor)==2 &&
                           (major>6 || (major==6&&minor>=2));
    return header.magic==ESP_IMAGE_HEADER_MAGIC && header.chip_id==ESP_CHIP_ID_ESP32C3 &&
           desc.magic_word==ESP_APP_DESC_MAGIC_WORD && ota_version &&
           std::strncmp(desc.project_name,esp_app_get_description()->project_name,sizeof desc.project_name)==0;
}
}

bool ota_init() {
    guard=xSemaphoreCreateMutex();
    if(!guard)return false;
    const auto *running=esp_ota_get_running_partition();
    const auto *next=esp_ota_get_next_update_partition(nullptr);
    if(running && next && next->address!=running->address &&
       esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_OTA,nullptr))
        target=next;
    if(!target)ESP_LOGW(TAG,"No distinct OTA slot; firmware upload disabled");
    return target!=nullptr;
}
void ota_toggle_unlock(){
    if(!guard||!target)return;
    Lock lock; gate.toggle(ms(),esp_random());
}
ota_window_t ota_window(){
    if(!guard||!target)return {};
    Lock lock; return gate.snapshot(ms(),target->size);
}
bool ota_pending_boot(){
    esp_ota_img_states_t s{};
    return esp_ota_get_state_partition(esp_ota_get_running_partition(),&s)==ESP_OK && s==ESP_OTA_IMG_PENDING_VERIFY;
}
void ota_finish_boot(bool healthy){
    if(!ota_pending_boot())return;
    if(healthy && esp_ota_mark_app_valid_cancel_rollback()==ESP_OK){
        ESP_LOGI(TAG,"OTA boot confirmed");return;
    }
    ESP_LOGE(TAG,"OTA self-check failed; rolling back");
    esp_err_t e=esp_ota_mark_app_invalid_rollback_and_reboot();
    ESP_LOGE(TAG,"Rollback unavailable: %s",esp_err_to_name(e));
    // Do not spin on failed health; user can retain access or recover using USB.
}

esp_err_t ota_upload(httpd_req_t *r){
    if(!target||!guard)return reject(r,"503 Service Unavailable","{\"error\":\"OTA slot unavailable\"}");
    char type[40]{}, pin[16]{};
    if(httpd_req_get_hdr_value_str(r,"Content-Type",type,sizeof type)!=ESP_OK ||
       std::strcmp(type,"application/octet-stream")!=0)
        return reject(r,"415 Unsupported Media Type","{\"error\":\"Select application .bin\"}");
    if(r->content_len<header_size || r->content_len>target->size)
        return reject(r,"413 Payload Too Large","{\"error\":\"Invalid image size or exceeds OTA slot\"}");
    state_t s{};
    if(!app_state_snapshot(&s)||s.focus==FOCUS_RUNNING||s.ring||s.focus_alert)
        return reject(r,"409 Conflict","{\"error\":\"Pause Focus and acknowledge alerts before updating\"}");
    if(httpd_req_get_hdr_value_str(r,"X-OTA-Code",pin,sizeof pin)!=ESP_OK)
        return reject(r,"403 Forbidden","{\"error\":\"Unlock OTA on OLED\"}");
    uint32_t code=0;
    bool numeric=std::strlen(pin)==8;
    for(const char *p=pin;numeric&&*p;++p) {
        if(*p<'0'||*p>'9')numeric=false;
        else code=code*10+static_cast<uint32_t>(*p-'0');
    }
    if(!auth(numeric?code:0))
        return reject(r,"403 Forbidden","{\"error\":\"Wrong/expired code or update already active\"}");

    // Fixed-size RAM buffer, streaming directly to inactive application slot.
    std::unique_ptr<uint8_t[]> buf(new(std::nothrow) uint8_t[chunk]);
    if(!buf)return failed(r,"503 Service Unavailable","{\"error\":\"Not enough memory\"}");
    const int64_t deadline=esp_timer_get_time()+240000000LL;
    size_t first=0;
    unsigned timeouts=0;
    while(first<header_size){
        const int n=httpd_req_recv(r,reinterpret_cast<char*>(buf.get())+first,header_size-first);
        if(n==HTTPD_SOCK_ERR_TIMEOUT && ++timeouts<4 && esp_timer_get_time()<deadline)continue;
        if(n<=0 || esp_timer_get_time()>=deadline)
            return failed(r,"408 Request Timeout","{\"error\":\"Incomplete image header\"}");
        first+=static_cast<size_t>(n);timeouts=0;
    }
    if(!compatible(buf.get()))
        return failed(r,"400 Bad Request","{\"error\":\"Wrong app or version; upload oled_test.bin from V6.2+\"}");
    esp_ota_handle_t handle{};
    esp_err_t e=esp_ota_begin(target,r->content_len,&handle);
    if(e!=ESP_OK){ESP_LOGE(TAG,"OTA begin: %s",esp_err_to_name(e));return failed(r,"500 Internal Server Error","{\"error\":\"Cannot open OTA partition\"}");}
    e=esp_ota_write(handle,buf.get(),first);
    size_t received=first;
    timeouts=0;
    while(e==ESP_OK && received<r->content_len){
        if(esp_timer_get_time()>=deadline){e=ESP_ERR_TIMEOUT;break;}
        const int n=httpd_req_recv(r,reinterpret_cast<char*>(buf.get()),std::min(chunk,r->content_len-received));
        if(n==HTTPD_SOCK_ERR_TIMEOUT && ++timeouts<4)continue;
        if(n<=0){e=ESP_FAIL;break;}
        timeouts=0; e=esp_ota_write(handle,buf.get(),n);
        if(e==ESP_OK){received+=static_cast<size_t>(n);progress(static_cast<unsigned>(received*100ULL/r->content_len));}
        vTaskDelay(1);
    }
    if(e!=ESP_OK || received!=r->content_len){
        esp_ota_abort(handle);ESP_LOGE(TAG,"OTA upload interrupted: %s",esp_err_to_name(e));
        return failed(r,"400 Bad Request","{\"error\":\"Upload interrupted; old firmware retained\"}");
    }
    // esp_ota_end validates the complete image; handle is consumed on success/failure.
    e=esp_ota_end(handle);
    if(e!=ESP_OK){ESP_LOGE(TAG,"OTA verify: %s",esp_err_to_name(e));return failed(r,"400 Bad Request","{\"error\":\"Image validation failed; old firmware retained\"}");}
    e=esp_ota_set_boot_partition(target);
    if(e!=ESP_OK){ESP_LOGE(TAG,"OTA switch: %s",esp_err_to_name(e));return failed(r,"500 Internal Server Error","{\"error\":\"Cannot select new boot partition\"}");}
    progress(100);
    // After a successful switch keep gate busy until reboot. If task allocation
    // fails, user receives clear instruction to power-cycle manually.
    const bool restart=xTaskCreate(reboot_task,"OTAReboot",2048,nullptr,3,nullptr)==pdPASS;
    return reply(r,"200 OK",restart?"{\"ok\":true,\"rebooting\":true}":"{\"ok\":true,\"rebooting\":false}");
}
