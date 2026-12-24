#pragma once
#include <stdlib.h>  // the real one brings calloc() and free() along
#define ESP_LOGI(tag, ...) ((void)(tag))
#define ESP_LOGD ESP_LOGI
