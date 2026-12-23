#pragma once
#include <cstdint>
// Mock only the fields read by V6.2; these shapes preserve real header lengths.
constexpr uint8_t ESP_IMAGE_HEADER_MAGIC=0xe9;
constexpr uint16_t ESP_CHIP_ID_ESP32C3=5;
struct esp_image_header_t { uint8_t magic; uint8_t pad1; uint16_t chip_id; uint8_t pad2[20]; };
struct esp_image_segment_header_t { uint32_t load_addr,data_len; };
