#pragma once
#include <cstdint>
constexpr int ESP_MAC_WIFI_SOFTAP = 1;
void esp_read_mac(uint8_t* mac, int type);
