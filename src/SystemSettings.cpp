#include "SystemSettings.h"

#include <algorithm>

void readSettings(SystemSettings& settings, const JsonObjectConst json) {
    settings.debug = json["debug"] | settings.debug;
    settings.timezone = json["timezone"] | settings.timezone;

    const JsonObjectConst display = json["display"];
    DisplayConfig& out = settings.display;
    out.brightness = std::min<uint8_t>(display["brightness"] | out.brightness, MaxBrightness);
    out.doubleBuffer = display["doubleBuffer"] | out.doubleBuffer;
    out.orientation = parseOrientationMode(display["orientation"] | "", out.orientation);
}

void writeSettings(const SystemSettings& settings, const JsonObject json) {
    json["debug"] = settings.debug;
    json["timezone"] = settings.timezone;
    const JsonObject display = json["display"].to<JsonObject>();
    display["brightness"] = settings.display.brightness;
    display["doubleBuffer"] = settings.display.doubleBuffer;
    display["orientation"] = orientationModeName(settings.display.orientation);
}
