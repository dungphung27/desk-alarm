#pragma once
#include "esp_err.h"
#include <cstddef>
#include <string>
#include <vector>
#include <cstdint>
struct httpd_req_t {
 size_t content_len=0,offset=0; std::string type="application/octet-stream",pin,status,response;
 std::vector<uint8_t> body;
};
constexpr int HTTPD_SOCK_ERR_TIMEOUT=-3;
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t*,const char*,char*,size_t);
esp_err_t httpd_resp_set_status(httpd_req_t*,const char*);
esp_err_t httpd_resp_set_type(httpd_req_t*,const char*);
esp_err_t httpd_resp_set_hdr(httpd_req_t*,const char*,const char*);
esp_err_t httpd_resp_sendstr(httpd_req_t*,const char*);
int httpd_req_recv(httpd_req_t*,char*,size_t);
