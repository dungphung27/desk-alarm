#pragma once
#include <cstdint>
constexpr uint32_t ESP_APP_DESC_MAGIC_WORD=0xabcd5432;
struct esp_app_desc_t { uint32_t magic_word; char project_name[32];char version[32];uint8_t padding[188]; };
const esp_app_desc_t*esp_app_get_description();
