#include "diag/Diagnostics.h"

#include <Arduino.h>
#include <WiFi.h>
#include "Log.h"
#include "Storage.h"
#include "SystemClock.h"
#include "SystemManager.h"
#include "apps/PsramJson.h"
#include "diag/CrashRecord.h"
#include "diag/ResetHistory.h"
#include "ota/FirmwareUpdate.h"

namespace {
    constexpr const char* HistoryFile = "/resets.json";
    constexpr uint32_t UpdateMs = 1000;
    /// How often the log says how much memory there is, so that a leak shows
    constexpr uint32_t MemoryLogMs = 5 * 60 * 1000;
    /// Of the log from before a fault
    constexpr size_t MaxLogLength = 2048;

    JsonDocument& history() {
        static JsonDocument doc(PsramJson::allocator());
        return doc;
    }

    void logWifiChanges() {
        // The driver goes on trying, and reports every time that it fails
        static bool connected = false;
        WiFi.onEvent([](const arduino_event_id_t event, const arduino_event_info_t info) {
            if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
                connected = true;
                LOGF("WiFi: connected, %d dBm\n", static_cast<int>(WiFi.RSSI()));
            } else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED && connected) {
                connected = false;
                const auto reason = static_cast<wifi_err_reason_t>(info.wifi_sta_disconnected.reason);
                LOGF("WiFi: connection lost, %s\n", WiFi.disconnectReasonName(reason));
            }
        });
    }
}

namespace Diagnostics {
    void begin() {
        JsonDocument& doc = history();
        // Anything else would be lost with it
        if (!Storage::load(HistoryFile, doc) || !doc.is<JsonArray>()) doc.to<JsonArray>();

        JsonDocument latest(PsramJson::allocator());
        const JsonObject entry = latest.to<JsonObject>();
        entry["reason"] = SystemManager::resetReason();
        const bool fault = SystemManager::wasFault();
        entry["fault"] = fault;
        CrashRecord::take(entry);
        if (const std::string log = Log::beforeRestart(MaxLogLength); fault && !log.empty()) entry["log"] = log;
        LOGF("Restarted: %s\n", SystemManager::resetReason());
        ResetHistory::add(doc, entry);
        if (!Storage::save(HistoryFile, doc)) LOGF("Diagnostics: the restart couldn't be saved\n");

        logWifiChanges();
    }

    void update(const uint32_t nowMs, const std::string& activeApp) {
        static uint32_t updatedMs = 0;
        static uint32_t loggedMs = 0;
        static bool first = true;
        if (!first && nowMs - updatedMs < UpdateMs) return;
        updatedMs = nowMs;

        CrashRecord::Vitals vitals{};
        vitals.ranSeconds = static_cast<uint32_t>(esp_timer_get_time() / 1000000);
        vitals.time = static_cast<uint32_t>(SystemClock::epochMs() / 1000);
        vitals.heapFree = ESP.getFreeHeap();
        vitals.heapLowest = ESP.getMinFreeHeap();
        vitals.heapLargest = ESP.getMaxAllocHeap();
        vitals.psramFree = ESP.getFreePsram();
        strlcpy(vitals.app, activeApp.c_str(), sizeof(vitals.app));
        strlcpy(vitals.version, FirmwareUpdate::version(), sizeof(vitals.version));
        CrashRecord::update(vitals);

        if (!first && nowMs - loggedMs < MemoryLogMs) return;
        loggedMs = nowMs;
        first = false;
        LOGF("Memory: %u KB free, lowest %u KB, largest block %u KB, PSRAM %u KB\n", static_cast<unsigned>(vitals.heapFree / 1024),
             static_cast<unsigned>(vitals.heapLowest / 1024), static_cast<unsigned>(vitals.heapLargest / 1024),
             static_cast<unsigned>(vitals.psramFree / 1024));
    }

    void noteRestart(const std::string& why) {
        CrashRecord::note(why.c_str());
    }

    JsonArrayConst resets() {
        return history().as<JsonArrayConst>();
    }
}
