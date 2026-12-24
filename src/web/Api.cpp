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
            // These change nothing. Foreign pages can send them, but browsers don't show them the answer
            // (the SDK has an HTTP_GET too, with another value, hence the full names)
            const WebRequestMethod method = request->method();
            if (method == AsyncWebRequestMethod::HTTP_GET || method == AsyncWebRequestMethod::HTTP_HEAD ||
                method == AsyncWebRequestMethod::HTTP_OPTIONS) return false;

            // Browsers always name the page's origin on the others; curl and scripts have none to name
            const AsyncWebHeader* origin = request->getHeader("Origin");
            return origin && !isSameOrigin(origin->value().c_str(), request->host().c_str());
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
