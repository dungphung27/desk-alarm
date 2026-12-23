#pragma once
#include <cstdint>
struct esp_partition_t { uint32_t address,size; char label[17]; };
constexpr int ESP_PARTITION_TYPE_DATA=1,ESP_PARTITION_SUBTYPE_DATA_OTA=0;
const esp_partition_t*esp_partition_find_first(int,int,const char*);
