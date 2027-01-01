#include "apps/CrashGuard.h"

#include <cstring>
#include <Arduino.h>
#include <esp_task_wdt.h>

namespace {
    constexpr uint32_t Marker = 0x41505053;  // "APPS"

    // Survives a restart, but not the power going off: then it holds anything
    RTC_NOINIT_ATTR struct {
        uint32_t marker;
        char id[36];
    } running;
}

CrashGuard::CrashGuard(const char* id) {
    strncpy(running.id, id, sizeof(running.id) - 1);
    running.id[sizeof(running.id) - 1] = '\0';
    running.marker = Marker;
    // The web server's task is watched already, and stays so. Fails for that one
    _watched = esp_task_wdt_status(nullptr) != ESP_OK && esp_task_wdt_add(nullptr) == ESP_OK;
}

CrashGuard::~CrashGuard() {
    if (_watched) esp_task_wdt_delete(nullptr);
    running.marker = 0;
}

std::string CrashGuard::takeCrashed() {
    const bool marked = running.marker == Marker;
    running.marker = 0;
    switch (esp_reset_reason()) {
        case ESP_RST_PANIC:
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT:
            break;
        default:
            return {};
    }
    if (!marked) return {};
    running.id[sizeof(running.id) - 1] = '\0';
    return running.id;
}
