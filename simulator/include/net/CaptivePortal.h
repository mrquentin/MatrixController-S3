#pragma once
#include <string>
#include <ESPAsyncWebServer.h>
#include "SystemManager.h"

/// The setup network without its web page: only whether a phone has joined, as chosen in the simulator.
struct CaptivePortal {
    static inline bool started = false;

    CaptivePortal(AsyncWebServer&, SystemManager&) {}
    void begin(const std::string&, const std::string&) {
        started = true;
        _startedMs = millis();
    }
    void loop() {}
    int connectedDevices() const;
    /// Nobody ever uses the web page
    uint32_t lastUsedMs() const { return _startedMs; }

private:
    uint32_t _startedMs = 0;
};
