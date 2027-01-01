#include "apps/AppStoreRoutes.h"

#include <AsyncJson.h>
#include "Log.h"
#include "apps/AppPackage.h"
#include "apps/PsramJson.h"
#include "web/Api.h"
#include "web/Authorize.h"

namespace {
    /// Answers with why a change wasn't made, or that it was.
    void answer(AsyncWebServerRequest* request, const char* problem) {
        if (problem) sendError(request, 409, problem);
        else sendOk(request);
    }

    /// A package being uploaded. The request frees it with free(), so it can't have a destructor
    struct Upload {
        Refusal refusal;
        size_t size;
        size_t received;
        uint8_t data[1];
    };
}

void addAppStoreRoutes(AsyncWebServer& server, AppManager& apps, AppCatalog& catalog, const FirmwareUpdate& update) {
    // A route also matches the paths below it, so these come before "/api/apps/catalog" and "/api/apps"

    server.on("/api/apps/catalog/refresh", HTTP_POST, [&catalog](AsyncWebServerRequest* request) {
        if (!catalog.refresh()) {
            sendError(request, 409, "The apps are being looked up or installed already");
            return;
        }
        sendOk(request, 202);
    });

    // Body: {"repository": "owner/name", "id": "weather", "version": "1.2.0", "sha256": "...",
    // "permissions": {...}}, all as in the catalog. Also updates an installed app.
    // Runs in the background, GET /api/apps/catalog tells the result
    server.on("/api/apps/catalog/install", HTTP_POST, [&catalog, &update](AsyncWebServerRequest* request, JsonVariant& json) {
        LOGF("Request to %s\n", request->url().c_str());
        if (!authorize(request)) return;
        if (!update.canStart()) {
            sendError(request, 409, "Wait for the firmware update to finish");
            return;
        }
        AppPermissions permissions;
        permissions.read(json["permissions"]);
        if (!catalog.install(json["repository"] | "", json["id"] | "", json["version"] | "", json["sha256"] | "", permissions)) {
            sendError(request, 409, "The apps are being looked up or installed already");
            return;
        }
        sendOk(request, 202);
    });

    // Body: {"name": "owner/name"}, or its address on github.com
    server.on("/api/apps/repositories/add", HTTP_POST, [&apps](AsyncWebServerRequest* request, JsonVariant& json) {
        LOGF("Request to %s\n", request->url().c_str());
        if (!authorize(request)) return;
        const std::string name = AppPackage::repositoryName(json["name"] | "");
        if (name.empty()) {
            sendError(request, 400, "Enter a GitHub repository, like owner/name");
            return;
        }
        answer(request, apps.addRepository(name));
    });
    server.on("/api/apps/repositories/remove", HTTP_POST, [&apps](AsyncWebServerRequest* request, JsonVariant& json) {
        LOGF("Request to %s\n", request->url().c_str());
        if (authorize(request)) answer(request, apps.removeRepository(json["name"] | ""));
    });

    // Body: {"id": "weather", "settings": true to delete its settings too}
    server.on("/api/apps/remove", HTTP_POST, [&apps](AsyncWebServerRequest* request, JsonVariant& json) {
        LOGF("Request to %s\n", request->url().c_str());
        if (authorize(request)) answer(request, apps.remove(json["id"] | "", json["settings"] | false));
    });
    // Body: {"id": "weather"}
    server.on("/api/apps/rollback", HTTP_POST, [&apps](AsyncWebServerRequest* request, JsonVariant& json) {
        LOGF("Request to %s\n", request->url().c_str());
        if (authorize(request)) answer(request, apps.rollBack(json["id"] | ""));
    });

    // Body: a package from sdk/build.py as application/octet-stream
    server.on("/api/apps/upload", HTTP_POST, [&apps, &update](AsyncWebServerRequest* request) {
        const auto* upload = static_cast<const Upload*>(request->_tempObject);
        if (!upload) {
            sendError(request, 400, "No package received, or not enough memory for it");
        } else if (upload->refusal.status) {
            sendError(request, upload->refusal.status, upload->refusal.message);
        } else if (upload->received != upload->size) {
            sendError(request, 400, "The package is incomplete");
        } else if (!update.canStart()) {
            sendError(request, 409, "Wait for the firmware update to finish");
        } else {
            answer(request, apps.install(upload->data, upload->size, ""));
        }
    }, nullptr, [](AsyncWebServerRequest* request, uint8_t* data, const size_t length, const size_t index, const size_t total) {
        if (index == 0 && !request->_tempObject) {
            LOGF("Request to %s, %u bytes\n", request->url().c_str(), static_cast<unsigned>(total));
            Refusal refusal = checkPassword(request);
            if (!refusal.status && total > AppPackage::MaxSize) refusal = {413, "The package is too large"};
            // The rest of a refused upload is still received, just not kept
            const size_t size = refusal.status ? 0 : total;
            auto* upload = static_cast<Upload*>(heap_caps_malloc(sizeof(Upload) + size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
            if (upload) *upload = {refusal, size, 0, {}};
            request->_tempObject = upload;
        }
        auto* upload = static_cast<Upload*>(request->_tempObject);
        if (!upload || upload->refusal.status || index != upload->received || length > upload->size - index) return;
        memcpy(upload->data + index, data, length);
        upload->received += length;
    });

    server.on("/api/apps/catalog", HTTP_GET, [&catalog](AsyncWebServerRequest* request) {
        JsonDocument doc(PsramJson::allocator());
        catalog.describe(doc.to<JsonObject>());
        sendJson(request, doc);
    });
}
