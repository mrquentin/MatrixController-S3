#pragma once
#include <Arduino.h>

struct IPAddress {
    uint8_t bytes[4];
    uint8_t operator[](int i) const { return bytes[i]; }
    String toString() const { return ""; }  // only logged
};

enum wl_status_t { WL_NO_SSID_AVAIL = 1, WL_CONNECTED = 3, WL_CONNECT_FAILED = 4, WL_DISCONNECTED = 6 };
constexpr int WIFI_STA = 1;

/// The board's radio. boot.cpp answers from the scenario chosen on the page.
struct SimulatedWiFi {
    void mode(int) {}
    void begin(const char* ssid = nullptr, const char* password = nullptr);
    void disconnect(bool) {}
    wl_status_t status() const;
    IPAddress localIP() const { return {{192, 168, 1, 42}}; }

    // Only declared, like SimulatedChip's in Arduino.h
    int32_t RSSI() const;
    int32_t channel() const;
    IPAddress gatewayIP() const;
    String macAddress() const;
};
inline SimulatedWiFi WiFi;
