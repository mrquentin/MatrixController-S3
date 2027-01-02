#include "diag/DiagnosticsRoutes.h"

#include <Arduino.h>
#include <cstdlib>
#include "Log.h"
#include "SystemManager.h"
#include "apps/PsramJson.h"
#include "diag/Diagnostics.h"
#include "diag/ResetHistory.h"
#include "ota/FirmwareUpdate.h"
#include "web/Api.h"

namespace {
    /// Of the log in one answer. The page asks again for the rest
    constexpr size_t MaxPart = 8 * 1024;
}

void addDiagnosticsRoutes(AsyncWebServer& server) {
    // ?after=: the "end" of the last answer, for only what was added since. "boot" changes with every start, when
    // positions begin at 0 again
    server.on("/api/system/log", HTTP_GET, [](AsyncWebServerRequest* request) {
        const AsyncWebParameter* after = request->getParam("after");
        uint32_t from = after ? strtoul(after->value().c_str(), nullptr, 10) : 0;
        JsonDocument doc(PsramJson::allocator());
        const std::string text = Log::read(from, MaxPart);
        doc["boot"] = Log::bootId();
        doc["from"] = from;
        doc["end"] = from + text.size();
        doc["text"] = text;
        sendJson(request, doc);
    });

    server.on("/api/system/resets", HTTP_GET, [](AsyncWebServerRequest* request) {
        JsonDocument doc(PsramJson::allocator());
        doc["resets"] = Diagnostics::resets();
        sendJson(request, doc);
    });

    server.on("/api/system/report", HTTP_GET, [](AsyncWebServerRequest* request) {
        char head[200];
        snprintf(head, sizeof(head), "Matrix Controller %s, up for %u s\nFree heap: %u bytes, lowest %u, largest block %u. Free PSRAM: %u\n",
                 FirmwareUpdate::version(), static_cast<unsigned>(esp_timer_get_time() / 1000000), static_cast<unsigned>(ESP.getFreeHeap()),
                 static_cast<unsigned>(ESP.getMinFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()), static_cast<unsigned>(ESP.getFreePsram()));
        uint32_t from = 0;
        std::string report = head;
        report += "\n== Restarts, newest first ==\n" + ResetHistory::describe(Diagnostics::resets());
        report += "\n== Log since the last one ==\n" + Log::read(from, SIZE_MAX);
        request->send(200, "text/plain; charset=utf-8", report.c_str());
    });
}
