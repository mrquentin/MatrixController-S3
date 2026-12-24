#include "web/Api.h"

#include "web/Origin.h"

namespace {
    /// Takes the requests other sites' pages send to change something, and answers them with a 403.
    ///
    /// A handler rather than a middleware: the server runs middlewares once the whole body is in,
    /// too late for an upload written to flash as it arrives. It picks the handler as soon as the
    /// headers are in, and gives the body only to that one, which here ignores it.
    class ForeignPageHandler : public AsyncWebHandler {
    public:
        bool canHandle(AsyncWebServerRequest* request) const override {
            // These change no settings (at most, asking for the WiFi networks starts a new scan). Foreign
            // pages can send them, but browsers don't show them the answer
            const WebRequestMethod method = request->method();
            const bool readOnly = method == HTTP_GET || method == HTTP_HEAD || method == HTTP_OPTIONS;
            const AsyncWebHeader* origin = request->getHeader("Origin");
            return isForeignChange(readOnly, origin ? origin->value().c_str() : nullptr, request->host().c_str());
        }

        void handleRequest(AsyncWebServerRequest* request) override {
            sendError(request, 403, "Refused: the request came from another site's page");
        }
    };
}

void sendJson(AsyncWebServerRequest* request, const JsonDocument& doc, const int status) {
    String response;
    serializeJson(doc, response);
    request->send(status, "application/json", response);
}

void sendOk(AsyncWebServerRequest* request, const int status) {
    request->send(status, "application/json", "{\"result\":\"success\"}");
}

void sendError(AsyncWebServerRequest* request, const int status, const char* details) {
    JsonDocument doc;
    doc["result"] = "error";
    doc["details"] = details;
    sendJson(request, doc, status);
}

void refuseForeignPages(AsyncWebServer& server) {
    server.addHandler(new ForeignPageHandler());
}
