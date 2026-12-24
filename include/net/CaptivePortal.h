#pragma once

#ifndef _CAPTIVEPORTAL_h
#define _CAPTIVEPORTAL_h

#include <atomic>
#include <cstdint>
#include <string>
#include <DNSServer.h>
#include <ESPAsyncWebServer.h>
#include "SystemManager.h"

/// Setup mode: the board runs its own WiFi network and answers every DNS lookup with its own
/// address, so phones that join it open a "sign in" page where the WiFi to use is chosen.
/// Saving stores the credentials (see WifiStore) and restarts the board to join the network.
class CaptivePortal {
public:
    CaptivePortal(AsyncWebServer& server, SystemManager& system);

    /// Starts the setup network and registers the portal pages. Call server.begin() afterwards.
    void begin(const std::string& ssid, const std::string& password);

    /// Answers DNS queries. Call from loop().
    void loop();

    /// Number of devices currently joined to the setup network.
    [[nodiscard]] int connectedDevices() const;

    /// millis() when somebody last touched or typed on the page, or when the network started. What
    /// phones do by themselves (joining, looking for the internet, opening the page) doesn't count.
    [[nodiscard]] uint32_t lastUsedMs() const { return _lastUsedMs; }

private:
    void addRoutes();

    AsyncWebServer& _server;
    SystemManager& _system;
    DNSServer _dns;
    // Written by the web server's task, read by loop()
    std::atomic<uint32_t> _lastUsedMs{0};
};

#endif
