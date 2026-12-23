#pragma once
#include "esp_http_server.h"
bool ota_init();
bool ota_pending_boot();
void ota_finish_boot(bool healthy);
esp_err_t ota_upload(httpd_req_t *req);
