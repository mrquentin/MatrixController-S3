#pragma once
#include <string>
#include <ESPAsyncWebServer.h>
#include "SystemManager.h"

/// The setup network without its web page: only whether a phone has joined, as chosen in the simulator.
struct CaptivePortal {
    static inline bool started = false;

    CaptivePortal(AsyncWebServer&, SystemManager&) {}
    void begin(const std::string&, const std::string&) { started = true; }
    void loop() {}
    int connectedDevices() const;
};
