#include "web/MirrorRoutes.h"

#include <Arduino.h>
#include <algorithm>
#include <cstring>
#include "web/Api.h"

namespace {
    // Without any sign of life from the browser. The page gives up after as long, see mirror.ts
    constexpr uint32_t ViewerGoneSeconds = 5;
}

void addMirrorRoutes(AsyncWebServer& server, FrameMirror& mirror) {
    server.on("/api/system/panel", HTTP_GET, [&mirror](AsyncWebServerRequest* request) {
        const FrameMirror::Answer answer = mirror.request(millis());
        if (!answer.frame) {
            sendError(request, 503, answer.problem);
            return;
        }
        // Sent piece by piece as the browser takes it. The answer holds on to the frame, and lets go
        // when it's sent or the connection is lost
        request->send("application/octet-stream", sizeof(FrameMirror::Frame),
                      [request, frame = answer.frame](uint8_t* buffer, const size_t maxLength, const size_t sent) {
                          // For viewers that just vanish. The web server turns this off when it starts
                          // to answer, and AsyncTCP's own ack timeout misses some of them
                          request->client()->setRxTimeout(ViewerGoneSeconds);
                          const size_t length = std::min(maxLength, sizeof(FrameMirror::Frame) - sent);
                          memcpy(buffer, reinterpret_cast<const uint8_t*>(frame.get()) + sent, length);
                          return length;
                      });
    });
}
