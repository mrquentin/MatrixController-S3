// Runs the firmware's own src/main.cpp in the browser, for the screens before the apps: setup() and
// loop() as they are, with their own delays. The page shows them on a Restart (ui/simulator/board.svelte.ts),
// in a module instance of its own, so that every boot starts with fresh memory like the board does.
//
// setup() blocks in delay(), which a browser can't. It runs on a fiber of its own instead: delay()
// goes back to the page until the simulated time has come.
#include <emscripten.h>
#include <emscripten/fiber.h>
#include <algorithm>
#include <Arduino.h>
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <WiFi.h>
#include "Nvs.h"
#include "apps/AppManager.h"

namespace {
    bool appsDue = false;

    /// Stands in for the firmware's AppManager, to tell when it would draw its first app. From there on
    /// the page shows the apps it already runs (main.cpp), which are the ones its settings apply to.
    struct PageApps {
        PageApps(const char*, const char*) {}
        void add(App&) {}
        void begin() {}
        void allowInstalledApps() {}
        std::string activeId() { return ""; }
        void render(IDisplay&, uint32_t) { appsDue = true; }
    };
}

/// Nothing can ask the simulated board for apps
struct PageCatalog {
    explicit PageCatalog(PageApps&) {}
};

#include "apps/AppCatalog.h"
#define AppManager PageApps
#define AppCatalog PageCatalog
#include "../src/main.cpp"
#undef AppManager
#undef AppCatalog

extern uint32_t elapsed;  // what millis() returns, in main.cpp

namespace {
    // Chosen on the page
    enum class Network { Joins, WrongPassword, NotFound };
    Network network = Network::Joins;
    bool phoneJoined = false;
    bool sensorPresent = true;
    Acceleration reading{0, -1, 0};

    // Made up: about how long the board takes to join or be turned down
    constexpr uint32_t AnswerMs = 2500;
    uint32_t joiningSince = 0;

    uint32_t runUntil = 0;
    bool restarted = false;
    bool started = false;
    uint32_t orientedMs = 0;  // how far orient() has come

    emscripten_fiber_t page, board;
    alignas(16) char boardStack[64 * 1024];
    alignas(16) char boardUnwound[16 * 1024];
    alignas(16) char pageUnwound[16 * 1024];

    void runFirmware(void*) {
        setup();
        while (true) loop();
    }
}

void delay(const uint32_t ms) {
    const uint32_t wake = elapsed + ms;
    // Signed: millis() starts over after 49 days
    while (static_cast<int32_t>(wake - runUntil) > 0) emscripten_fiber_swap(&board, &page);
    elapsed = wake;
}

void SimulatedChip::restart() {
    restarted = true;
    while (true) emscripten_fiber_swap(&board, &page);
}

void SimulatedWiFi::begin(const char*, const char*) { joiningSince = millis(); }
wl_status_t SimulatedWiFi::status() const {
    if (network == Network::NotFound) return WL_NO_SSID_AVAIL;
    if (millis() - joiningSince < AnswerMs) return WL_DISCONNECTED;
    return network == Network::Joins ? WL_CONNECTED : WL_CONNECT_FAILED;
}
int CaptivePortal::connectedDevices() const { return phoneJoined ? 1 : 0; }

bool Accelerometer::begin() {
    _address = sensorPresent ? 0x29 : 0;
    return sensorPresent;
}
bool Accelerometer::read(Acceleration& out) const {
    if (!isPresent() || !sensorPresent) return false;
    out = reading;
    return true;
}

// What the board has saved, all made up
namespace Nvs {
    std::string read(const char*, const char* key) {
        const std::string_view name(key);
        if (name == "ssid") return "Home WiFi";
        if (name == "password") return "not a real one";
        if (name == "setupPassword") return "matrx234";
        return "";
    }
    Lookup find(const char*, const char*) { return Lookup::Present; }
    bool write(const char*, const char*, const std::string&) { return true; }
    bool remove(const char*, const char*) { return true; }
}
void esp_read_mac(uint8_t* mac, int) {
    constexpr uint8_t fake[] = {0x02, 0, 0, 0, 0x05, 0xEE};
    std::copy(std::begin(fake), std::end(fake), mac);
}
esp_reset_reason_t esp_reset_reason() { return ESP_RST_POWERON; }
uint32_t esp_random() { return 4; }  // only for a setup password, and one is saved

void Log::begin() {}
void Log::setEnabled(bool) {}
void Diagnostics::begin() {}
void Diagnostics::update(uint32_t, const std::string&) {}
void Diagnostics::noteRestart(const std::string&) {}
void addDiagnosticsRoutes(AsyncWebServer&) {}
void TlsMemory::usePsram() {}
void SystemClock::begin(const std::string&) {}
void SystemClock::setTimezone(const std::string&) {}

// The web server and updates: nothing can reach the simulated board
void refuseForeignPages(AsyncWebServer&) {}
void addWebUiRoutes(AsyncWebServer&) {}
void addSystemRoutes(AsyncWebServer&, SystemManager&, Config&, const AutoOrientation&, const FrameStats&) {}
void addMirrorRoutes(AsyncWebServer&, FrameMirror&) {}
void addAppRoutes(AsyncWebServer&, PageApps&) {}
void addAppStoreRoutes(AsyncWebServer&, PageApps&, PageCatalog&, const FirmwareUpdate&) {}
void addWifiRoutes(AsyncWebServer&, SystemManager&) {}
void addUpdateRoutes(AsyncWebServer&, FirmwareUpdate&, NetworkUpload&, ReleaseUpdate&) {}
NetworkUpload::NetworkUpload(FirmwareUpdate& update) : _update(update) {}
void NetworkUpload::begin() {}
void NetworkUpload::handle() {}
void NetworkUpload::onProgress(std::function<void()>) {}
ReleaseUpdate::ReleaseUpdate(FirmwareUpdate& update) : _update(update) {}
void ReleaseUpdate::checkWhenDue(uint32_t) {}
bool UpdateScreen::draw(IDisplay&, uint32_t) { return false; }
void UpdateScreen::drawProgress(IDisplay&) {}

// Bounds of the RTC_NOINIT_ATTR variables, from the linker
extern "C" uint8_t __start_rtc_noinit[], __stop_rtc_noinit[];

extern "C" {
    /// network: 0 joins, 1 rejects the password, 2 isn't there.
    EMSCRIPTEN_KEEPALIVE void setWifi(int state, bool phone) {
        network = static_cast<Network>(state);
        phoneJoined = phone;
    }

    /// The accelerometer's readings in g.
    EMSCRIPTEN_KEEPALIVE void setAccelerometer(bool present, float x, float y, float z) {
        sensorPresent = present;
        reading = {x, y, z};
    }

    /// Saves the setting as the web UI does; the firmware applies it where it applies any other.
    EMSCRIPTEN_KEEPALIVE void setOrientationMode(const char* mode) {
        // A restarted board has its setting before setup() runs
        if (!Storage::isUsable(Storage::status())) Storage::begin();
        JsonDocument settings;
        settings["display"]["orientation"] = mode;
        (void)config.update(settings.as<JsonObjectConst>());
    }

    /// Lets the firmware run up to ms after its start. Returns nothing: the fiber switch loses it.
    EMSCRIPTEN_KEEPALIVE void runBoard(uint32_t ms) {
        if (!started) {
            started = true;
            emscripten_fiber_init_from_current_context(&page, pageUnwound, sizeof(pageUnwound));
            emscripten_fiber_init(&board, runFirmware, nullptr, boardStack, sizeof(boardStack), boardUnwound,
                                  sizeof(boardUnwound));
        }
        runUntil = ms;
        if (!restarted) emscripten_fiber_swap(&page, &board);
        orientedMs = elapsed;
    }

    /// 0 while starting, 1 once the setup network is up, 2 once it's the apps' turn, 3 when the board restarts.
    EMSCRIPTEN_KEEPALIVE int boardState() {
        return restarted ? 3 : appsDue ? 2 : CaptivePortal::started ? 1 : 0;
    }
    EMSCRIPTEN_KEEPALIVE uint32_t boardMillis() { return elapsed; }
    EMSCRIPTEN_KEEPALIVE const Color* boardPixels() { return MatrixPanel_I2S_DMA::shown; }
    EMSCRIPTEN_KEEPALIVE uint8_t* rtcMemory() { return __start_rtc_noinit; }
    EMSCRIPTEN_KEEPALIVE int rtcMemorySize() { return __stop_rtc_noinit - __start_rtc_noinit; }

    /// loop()'s orientation steps up to ms, for while the page draws the apps itself. Every millisecond
    /// like loop(), not once per frame of the page, or the panel would turn later on a slow computer.
    EMSCRIPTEN_KEEPALIVE void orient(uint32_t ms) {
        if (!started) {
            started = true;
            autoOrientation.begin(config.get().display.orientation);
        }
        applySavedConfig();
        while (orientedMs != ms) autoOrientation.update(++orientedMs);
    }

    /// What the web UI's status page is told about the orientation.
    EMSCRIPTEN_KEEPALIVE const char* describeOrientation() {
        static std::string json;
        JsonDocument status;
        autoOrientation.describe(status.to<JsonObject>());
        json.clear();
        serializeJson(status, json);
        return json.c_str();
    }
}
