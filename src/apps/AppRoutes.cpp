#include "apps/AppRoutes.h"

#include <AsyncJson.h>
#include "Log.h"
#include "Storage.h"
#include "web/Api.h"

namespace {
    /// Answers a change that failed. Returns false if there is nothing to answer yet.
    bool sendFailure(AsyncWebServerRequest* request, const AppManager::Result result) {
        switch (result) {
            case AppManager::Result::Ok: return false;
            case AppManager::Result::UnknownApp: sendError(request, 404, "unknown app"); return true;
            case AppManager::Result::NotSaved:
                sendError(request, 500, Storage::notSavedMessage());
                return true;
            case AppManager::Result::Failed: sendError(request, 409, "The app has stopped. Show it again to restart it"); return true;
            case AppManager::Result::NotYet:
                sendError(request, 503, "Apps start half a minute after a firmware update, try again then");
                return true;
        }
        return false;
    }
}

void addAppRoutes(AsyncWebServer& server, AppManager& apps) {
    // Before /api/apps, which also matches the paths below it
    server.on("/api/apps/active", HTTP_GET, [&apps](AsyncWebServerRequest* request) {
        JsonDocument doc;
        apps.describeActive(doc.to<JsonObject>());
        sendJson(request, doc);
    });

    server.on("/api/apps", HTTP_GET, [&apps](AsyncWebServerRequest* request) {
        JsonDocument doc;
        apps.describe(doc.to<JsonObject>());
        sendJson(request, doc);
    });

    // Body: {"id": "clock"}
    server.on("/api/apps/active", HTTP_POST, [&apps](AsyncWebServerRequest* request, JsonVariant& json) {
        LOGF("Request to %s\n", request->url().c_str());
        const char* id = json["id"];
        if (!id) {
            sendError(request, 404, "unknown app");
            return;
        }
        if (!sendFailure(request, apps.activate(id))) sendOk(request);
    });

    // Body: {"enabled": true, "apps": [{"id": "clock", "seconds": 30}, ...]}, or one of the two. Responds with the rotation as applied
    server.on("/api/apps/rotation", HTTP_POST, [&apps](AsyncWebServerRequest* request, JsonVariant& json) {
        LOGF("Request to %s\n", request->url().c_str());
        if (!json.is<JsonObject>()) {
            sendError(request, 400, "enabled or apps is required");
            return;
        }
        JsonDocument doc;
        if (!sendFailure(request, apps.setRotation(json.as<JsonObjectConst>(), doc.to<JsonObject>()))) sendJson(request, doc);
    });

    // Body: {"id": "clock", "config": {...}}, for an installed app maybe with its "source". Responds with the settings the app actually applied
    server.on("/api/apps/config", HTTP_POST, [&apps](AsyncWebServerRequest* request, JsonVariant& json) {
        LOGF("Request to %s\n", request->url().c_str());
        const char* id = json["id"];
        const JsonObjectConst config = json["config"];
        if (!id || config.isNull()) {
            sendError(request, 400, "id and config are required");
            return;
        }

        JsonDocument doc;
        if (!sendFailure(request, apps.setConfig(id, config, doc["config"].to<JsonObject>(), json["source"]))) sendJson(request, doc);
    });
}
