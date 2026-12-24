#pragma once

#ifndef _SYSTEMSETTINGS_h
#define _SYSTEMSETTINGS_h

#include <string>
#include <ArduinoJson.h>
#include "display/DisplayConfig.h"

struct SystemSettings {
    bool debug = true;
    DisplayConfig display;
    /// POSIX TZ string, e.g. "CET-1CEST,M3.5.0,M10.5.0/3"
    std::string timezone = "UTC0";
};

/// Changes the settings that json has a usable value for. Ones that are missing or of the wrong type
/// keep their value, as does a brightness that isn't 0 to 255. One above MaxBrightness is lowered to it.
void readSettings(SystemSettings& settings, JsonObjectConst json);
/// Writes all settings into json, in the form readSettings() takes.
void writeSettings(const SystemSettings& settings, JsonObject json);

#endif
