#include "SystemRoutes.h"

#include <AsyncJson.h>
#include "Log.h"
#include "Storage.h"
#include "ota/FirmwareUpdate.h"
#include "web/Api.h"

void addSystemRoutes(AsyncWebServer& server, SystemManager& system, Config& config, const AutoOrientation& orientation,
                     const FrameStats& frames) {
    server.on("/api/system/status", HTTP_GET, [&system, &orientation, &frames](AsyncWebServerRequest* request) {
        JsonDocument doc;
        system.describe(doc.to<JsonObject>());
        const FrameStats::Figures figures = frames.read(millis());
        doc["frameRate"] = figures.framesPerSecond;
        doc["slowestFrameMs"] = figures.slowestMs;
        doc["firmwareVersion"] = FirmwareUpdate::version();
        doc["storage"] = Storage::statusName();
        orientation.describe(doc["orientation"].to<JsonObject>());
        sendJson(request, doc);
    });

    server.on("/api/system/config", HTTP_GET, [&config](AsyncWebServerRequest* request) {
        JsonDocument doc;
        config.describe(doc.to<JsonObject>());
        sendJson(request, doc);
    });

    // Body: the config as GET gives it, or only the settings to change. Applies without a restart,
    // except for what the panel only reads at start-up (see DisplayConfig)
    server.on("/api/system/config", HTTP_POST, [&config](AsyncWebServerRequest* request, JsonVariant& json) {
        LOGF("Request to %s\n", request->url().c_str());
        if (!json.is<JsonObjectConst>()) {
            sendError(request, 400, "The settings must be a JSON object");
        } else if (config.update(json.as<JsonObjectConst>())) {
            sendOk(request);
        } else {
            sendError(request, 500, Storage::notSavedMessage());
        }
    });

    server.on("/api/system/restart", HTTP_POST, [&system](AsyncWebServerRequest* request) {
        LOGF("Request to %s\n", request->url().c_str());
        sendOk(request);
        system.scheduleRestart("");
    });
}
