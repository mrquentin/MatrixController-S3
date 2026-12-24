#include "net/WifiSetup.h"

#include <Arduino.h>
#include <WiFi.h>
#include "Log.h"
#include "RestartPolicy.h"
#include "display/Text.h"
#include "ota/FirmwareUpdate.h"

namespace {
    // How long to leave a new attempt alone after the network rejected the last one
    constexpr uint32_t RejectedRetryMs = 5000;
    // Phone cameras read the image line by line and see stripes instead of the QR code unless the
    // panel refreshes fast and bright enough (see DisplayConfig::fastRefresh)
    constexpr uint8_t SetupMinBrightness = 96;
    // The screen only changes when a phone joins or leaves, a few redraws per second are plenty
    constexpr uint32_t SetupRedrawMs = 250;

    // Survives the software restart into setup mode (RTC memory isn't cleared by it) but not a power
    // cycle, which then simply tries the saved network again
    constexpr uint32_t SetupRequestMagic = 0x53455455;  // "SETU"
    RTC_NOINIT_ATTR uint32_t setupRequest;
}

WifiSetup::WifiSetup(AsyncWebServer& server, SystemManager& system) : _system(system), _portal(server, system) {}

bool WifiSetup::setupModeDue(const WifiCredentials& saved) {
    const bool due = saved.ssid.empty() || setupRequest == SetupRequestMagic;
    setupRequest = 0;
    return due;
}

void WifiSetup::adjustForSetupMode(DisplayConfig& config) {
    config.fastRefresh = true;
    if (config.brightness < SetupMinBrightness) config.brightness = SetupMinBrightness;
}

bool WifiSetup::join(IDisplay& display, const WifiCredentials& credentials) {
    LOGF("Connecting to \"%s\"...\n", credentials.ssid.c_str());
    WiFi.mode(WIFI_STA);
    WiFi.begin(credentials.ssid.c_str(), credentials.password.c_str());

    const uint32_t start = millis();
    uint32_t lastBegin = start;
    bool rejected = false;
    while (RestartPolicy::keepJoining(start, millis(), rejected, FirmwareUpdate::onProbation())) {
        const wl_status_t status = WiFi.status();
        if (status == WL_CONNECTED) {
            LOGF("Connected, IP address %s\n", WiFi.localIP().toString().c_str());
            return true;
        }
        rejected = status == WL_CONNECT_FAILED;
        // The core retries by itself except after a rejection, which normally ends this loop. On
        // probation it goes on, and the rejection may have been a glitch
        if (rejected && FirmwareUpdate::onProbation() && millis() - lastBegin >= RejectedRetryMs) {
            WiFi.begin();
            lastBegin = millis();
        }

        static constexpr const char* Dots[] = {".", "..", "..."};
        showStatus(display, "Connecting to", credentials.ssid, Dots[(millis() - start) / 400 % 3]);
        delay(50);
    }

    LOGF("Could not join \"%s\"%s\n", credentials.ssid.c_str(), rejected ? ", wrong password?" : "");
    WiFi.disconnect(true);
    // On probation, the time spent trying is what the firmware gets accepted for
    FirmwareUpdate::confirmWhenHealthy(millis() - start);
    return false;
}

void WifiSetup::restartIntoSetupMode(IDisplay& display, const std::string& ssid) {
    setupRequest = SetupRequestMagic;
    showStatus(display, "No WiFi", ssid, "Starting setup...");
    delay(2000);
    ESP.restart();
}

void WifiSetup::beginSetupMode(IDisplay& display, const std::string& savedSsid) {
    _savedSsid = savedSsid;
    _ssid = WifiStore::setupSsid();
    _password = WifiStore::setupPassword();

    // Standard WiFi QR format, understood by the iOS and Android cameras
    const std::string qrText = "WIFI:T:WPA;S:" + _ssid + ";P:" + _password + ";;";
    // Version 3 (29 modules) is the largest that fits the panel's height at 2x
    if (!_qr.generate(qrText.c_str(), 3)) LOGF("Setup QR code too large, showing text only\n");

    _portal.begin(_ssid, _password);
    _lastUsedMs = millis();
    drawSetupScreen(display, false);
}

void WifiSetup::loopSetupMode(IDisplay& display, const uint32_t now) {
    _portal.loop();
    if (now - _lastDrawMs <= SetupRedrawMs) return;
    _lastDrawMs = now;

    // The portal can only be reached from the setup network, so this covers its use too
    const bool phoneJoined = _portal.connectedDevices() > 0;
    if (phoneJoined) _lastUsedMs = now;
    drawSetupScreen(display, phoneJoined);

    // A normal restart: the request for setup mode was cleared when this boot read it
    if (RestartPolicy::leaveSetupMode(!_savedSsid.empty(), phoneJoined, _lastUsedMs, now)) {
        LOGF("Setup network unused, trying \"%s\" again\n", _savedSsid.c_str());
        _system.scheduleRestart(_savedSsid);
    }
}

void WifiSetup::drawSetupScreen(IDisplay& display, const bool phoneJoined) {
    display.clear();

    // QR code on the left (joins the setup network when scanned), details on the right
    int32_t textX = 2;
    if (_qr.size() > 0) {
        _qr.draw(display, 1, 1, 2, 1);
        textX = _qr.drawnSize(2, 1) + 3;
    }

    drawText(display, textX, 2, "WIFI SETUP", Colors::Cyan);
    drawText(display, textX, 14, "Network", Colors::Gray);
    drawText(display, textX, 23, _ssid, Colors::White);
    drawText(display, textX, 35, "Password", Colors::Gray);
    drawText(display, textX, 44, _password, Colors::White);
    drawText(display, textX, 56, phoneJoined ? "Joined" : "Scan QR", phoneJoined ? Colors::Green : Colors::Gray);
    display.present();
}
