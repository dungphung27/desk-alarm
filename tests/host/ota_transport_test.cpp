// Actual ota_service.cpp linked against controlled fakes, not real ESP flash.
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include "ota_service.hpp"
#include "ota_gate.hpp"
#include "app_events.hpp"
#include "esp_ota_ops.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
const esp_partition_t active{0x10000,0x1f0000,"ota_0"},inactive{0x200000,0x1f0000,"ota_1"},meta{0x3f0000,0x2000,"otadata"};
const esp_app_desc_t running{ESP_APP_DESC_MAGIC_WORD,"oled_test","6.2.0",{}};
static std::vector<uint8_t> written;
static bool began=false,aborted=false,boot_changed=false,pending=false,rolled_back=false;
static int64_t now_us=1000;
int64_t esp_timer_get_time(){return now_us+=1000;}
bool app_state_snapshot(state_t *s){*s={};return true;}
const esp_partition_t *esp_partition_find_first(int,int,const char*){return &meta;}
const esp_partition_t *esp_ota_get_running_partition(){return &active;}
const esp_partition_t *esp_ota_get_next_update_partition(const esp_partition_t*){return &inactive;}
const esp_app_desc_t *esp_app_get_description(){return &running;}
esp_err_t esp_ota_get_state_partition(const esp_partition_t*,esp_ota_img_states_t*s){*s=pending?ESP_OTA_IMG_PENDING_VERIFY:ESP_OTA_IMG_VALID;return ESP_OK;}
esp_err_t esp_ota_mark_app_valid_cancel_rollback(){pending=false;return ESP_OK;}
esp_err_t esp_ota_mark_app_invalid_rollback_and_reboot(){rolled_back=true;return ESP_OK;}
esp_err_t esp_ota_begin(const esp_partition_t*p,size_t,esp_ota_handle_t*h){assert(p==&inactive);*h=1;began=true;written.clear();return ESP_OK;}
esp_err_t esp_ota_write(esp_ota_handle_t,const void *data,size_t n){const auto*b=reinterpret_cast<const uint8_t*>(data);written.insert(written.end(),b,b+n);return ESP_OK;}
esp_err_t esp_ota_abort(esp_ota_handle_t){aborted=true;return ESP_OK;}
esp_err_t esp_ota_end(esp_ota_handle_t){return !written.empty()&&written.back()==0xab?ESP_OK:ESP_FAIL;}
esp_err_t esp_ota_set_boot_partition(const esp_partition_t*p){assert(p==&inactive);boot_changed=true;return ESP_OK;}
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t*r,const char*n,char*b,size_t len){
 const auto &s=strcmp(n,"Content-Type")==0?r->type:r->pin;
 if(s.empty()||s.size()>=len)return ESP_FAIL;
 memcpy(b,s.c_str(),s.size()+1);return ESP_OK;
}
esp_err_t httpd_resp_set_status(httpd_req_t*r,const char*s){r->status=s;return ESP_OK;}
esp_err_t httpd_resp_set_type(httpd_req_t*,const char*){return ESP_OK;}
esp_err_t httpd_resp_set_hdr(httpd_req_t*,const char*,const char*){return ESP_OK;}
esp_err_t httpd_resp_sendstr(httpd_req_t*r,const char*s){r->response=s;return ESP_OK;}
int httpd_req_recv(httpd_req_t*r,char*b,size_t n){
 if(r->offset==r->body.size())return 0;
 n=std::min({n,r->body.size()-r->offset,size_t(47)});
 memcpy(b,r->body.data()+r->offset,n);r->offset+=n;return n;
}
httpd_req_t image(const char*version="6.2.1",bool valid=true){
 httpd_req_t r;r.body.resize(8320);r.content_len=r.body.size();
 esp_image_header_t hdr{};hdr.magic=ESP_IMAGE_HEADER_MAGIC;hdr.chip_id=ESP_CHIP_ID_ESP32C3;
 memcpy(r.body.data(),&hdr,sizeof hdr);
 esp_app_desc_t d=running;strncpy(d.version,version,sizeof d.version-1);
 memcpy(r.body.data()+sizeof(hdr)+sizeof(esp_image_segment_header_t),&d,sizeof d);
 r.body.back()=valid?0xab:0xff;return r;
}
void open(httpd_req_t&r){ota_toggle_unlock();assert(ota_window().open);r.pin=std::to_string(ota_window().code);}
int main(){
 assert(ota_init()); assert(ota_window().capacity==0x1f0000);
 auto r=image();assert(ota_upload(&r)==ESP_FAIL&&!began&&!boot_changed);
 r=image("6.1.0");open(r);assert(ota_upload(&r)==ESP_FAIL&&!began&&!boot_changed);
 r=image();open(r);r.body.resize(512);assert(ota_upload(&r)==ESP_FAIL&&aborted&&!boot_changed);
 r=image("6.2.1",false);open(r);assert(ota_upload(&r)==ESP_FAIL&&!boot_changed);
 r=image();open(r);r.content_len=0x1f0001;assert(ota_upload(&r)==ESP_FAIL&&!boot_changed);ota_toggle_unlock();
 r=image();open(r);assert(ota_upload(&r)==ESP_OK&&boot_changed&&written==r.body);
 assert(ota_window().busy&&ota_window().progress==100);
 pending=true;ota_finish_boot(true);assert(!pending&&!rolled_back);
 pending=true;ota_finish_boot(false);assert(rolled_back);
 puts("PASS: real OTA handler with mocked ESP-IDF: locked, incompatible, truncated, invalid, oversize, valid image, boot confirmation/rollback");
}
