#pragma once
#include <cstddef>
#include "esp_err.h"

// Storage.cpp only looks at the flash when LittleFS can't be mounted, which never happens here
struct esp_partition_t;
constexpr int ESP_PARTITION_TYPE_DATA = 1, ESP_PARTITION_SUBTYPE_ANY = 0xFF;
inline const esp_partition_t* esp_partition_find_first(int, int, const char*) { return nullptr; }
inline esp_err_t esp_partition_read(const esp_partition_t*, size_t, void*, size_t) { return ESP_FAIL; }
