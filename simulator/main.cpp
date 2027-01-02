#include <emscripten.h>
#include <algorithm>
#include <ctime>
#include <fstream>
#include <optional>
#include "apps/AppManager.h"
#include "apps/ClockApp.h"
#include "display/DisplayConfig.h"
#include "faults.h"
#include "net/HttpJson.h"
#include "SystemClock.h"
#include "Log.h"
#include "Storage.h"
#include "F1SeasonData.h"
#include "F1Sessions.h"
#include "Tasks.h"

namespace {
    struct Panel final : IDisplay {
        Color pixels[PanelWidth * PanelHeight]{};
        uint16_t width() const override { return PanelWidth; }
        uint16_t height() const override { return PanelHeight; }
        void setPixel(int16_t x, int16_t y, Color color) override {
            if (x >= 0 && x < width() && y >= 0 && y < height()) pixels[y * width() + x] = color;
        }
        void fill(Color color) override { std::fill_n(pixels, width() * height(), color); }
        void present() override {} // JS reads the completed buffer after render returns.
    } panel;
    static_assert(sizeof(Color) == 3);

    constexpr auto path = "/apps.json";
    constexpr auto file = "/littlefs/apps.json";  // where Storage.cpp puts it
    AppManager apps(path, "/installed.json");
    ClockApp clockApp;
    int64_t epoch;
    int condition, flag;
    std::optional<int> temperature;  // in °C, instead of the one that goes with the weather
    bool closed;
    std::string response;
    const char* error;

    /// Like sendFailure() in src/apps/AppRoutes.cpp, with the reason in requestError(). A Restart loses nothing
    /// here: the page keeps the apps it runs
    bool failed(const AppManager::Result result) {
        if (result == AppManager::Result::Ok) return false;
        error = result == AppManager::Result::Failed ? "The app has stopped"
              : result == AppManager::Result::NotSaved ? "Applied, but couldn't be saved: it's lost when this page is reloaded"
                                                       : "unknown app";
        return true;
    }
}

void refreshApp(const char* id) { apps.refresh(id); }

uint32_t elapsed;  // boot.cpp moves it too, in a restarted board's own instance
uint32_t millis() { return elapsed; }
bool SystemClock::synced() { return true; }
int64_t SystemClock::epochMs() { return epoch; }
extern "C" time_t __wrap_time(time_t* dest) {
    const time_t now = epoch / 1000;
    if (dest) *dest = now;
    return now;
}
void Log::printf(const char*, ...) {}

int fetchJson(const String& url, JsonDocument& doc, const JsonDocument* filter, const HttpOptions& options) {
    int status;
    if (isSeasonRequest(url)) {
        return networkAnswers(Service::Season, url, options.timeoutMs, status) ? seasonResponse(url, doc, filter) : status;
    }
    if (!networkAnswers(Service::Weather, url, options.timeoutMs, status)) return status;
    if (url.find("geocoding") != String::npos) {
        // Omit name so WeatherApp uses the configured city.
        doc["results"][0]["latitude"] = 45;
        return HTTP_CODE_OK;
    }
    const bool imperial = url.find("fahrenheit") != String::npos;
    const int temp = temperature.value_or(condition == 71 ? -5 : condition == 0 ? 24 : 14);
    const auto degrees = [imperial](int c) { return imperial ? c * 1.8 + 32 : c; };
    auto current = doc["current"].to<JsonObject>();
    current["temperature_2m"] = degrees(temp);
    current["relative_humidity_2m"] = condition == 0 ? 45 : 84;
    current["weather_code"] = condition;
    current["wind_speed_10m"] = imperial ? 10 : 16;
    doc["daily"]["temperature_2m_max"][0] = degrees(temp + 3);
    doc["daily"]["temperature_2m_min"][0] = degrees(temp - 6);
    return HTTP_CODE_OK;
}

int postJson(const String& url, const String& body, JsonDocument& doc, const JsonDocument* filter,
             const HttpOptions& options) {
    int status;
    if (!networkAnswers(Service::Race, url, options.timeoutMs, status)) return status;
    return f1Response(body, flag, closed, doc, filter);
}

extern "C" {
    EMSCRIPTEN_KEEPALIVE void initPanel(const char* saved) {
        Storage::begin();
        std::ofstream(file) << saved;
        apps.add(clockApp);
        apps.begin();
        apps.allowInstalledApps();
    }

    EMSCRIPTEN_KEEPALIVE const char* requestApps(const char* action, const char* body) {
        error = "The simulator rejected the app request.";
        JsonDocument input, output;
        if (deserializeJson(input, body)) return nullptr;
        const char* id = input["id"] | "";
        const std::string_view op(action);
        if (op == "describe") {
            apps.describe(output.to<JsonObject>());
            output["width"] = PanelWidth;
            output["height"] = PanelHeight;
        } else if (op == "activate") {
            if (failed(apps.activate(id))) return nullptr;
        } else if (op == "active") {
            apps.describeActive(output.to<JsonObject>());
        } else if (op == "rotate") {
            if (failed(apps.setRotation(input.as<JsonObjectConst>(), output.to<JsonObject>()))) return nullptr;
        } else if (op == "configure") {
            if (failed(apps.setConfig(id, input["config"], output["config"].to<JsonObject>()))) return nullptr;
        } else return nullptr;
        response.clear();
        serializeJson(output, response);
        return response.c_str();
    }

    /// For shot.mjs: extreme temperatures take more room on the panel than the usual ones
    EMSCRIPTEN_KEEPALIVE void setTemperature(int celsius) {
        temperature = celsius;
        apps.refresh("weather");
    }

    /// Why requestApps last returned nullptr
    EMSCRIPTEN_KEEPALIVE const char* requestError() { return error; }

    /// Installs, removes and rolls back packages like src/apps/AppStoreRoutes.cpp. Returns why it failed, or nullptr
    EMSCRIPTEN_KEEPALIVE const char* installApp(const uint8_t* package, int size, const char* source) {
        return apps.install(package, size, source);
    }
    EMSCRIPTEN_KEEPALIVE const char* removeApp(const char* id, bool withSettings) { return apps.remove(id, withSettings); }
    EMSCRIPTEN_KEEPALIVE const char* rollBackApp(const char* id) { return apps.rollBack(id); }

    /// The saved settings, whatever a storage fault left of them: what the board starts with next time
    EMSCRIPTEN_KEEPALIVE const char* savedApps() {
        std::ifstream content(file);
        response.assign(std::istreambuf_iterator<char>(content), {});
        return response.c_str();
    }

    EMSCRIPTEN_KEEPALIVE const Color* frame(uint32_t ms, double wallTime, int code, int status, bool pit) {
        elapsed = ms;
        epoch = static_cast<int64_t>(wallTime);
        // New sample data shows right away, but only refreshes the app that uses it
        if (condition != code) apps.refresh("weather");
        if (flag != status || closed != pit) apps.refresh("f1");
        condition = code;
        flag = status;
        closed = pit;
        // On the board the network answers between two frames. Here all it has to say comes before the next one
        runTasks();
        apps.step(ms);
        do runTasks(); while (apps.step(ms));
        apps.render(panel, ms);
        return panel.pixels;
    }
}
