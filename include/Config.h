#pragma once

#ifndef _CONFIG_h
#define _CONFIG_h

#include <atomic>
#include <mutex>
#include <ArduinoJson.h>
#include "SystemSettings.h"

/// The system settings, kept in a JSON file (see Storage). What get() returns is always usable,
/// whatever is in the file or passed to update(). Safe to use from any task.
class Config {
public:
    explicit Config(const char* filePath);

    /// Reads the file. Settings it doesn't have get their default.
    void load();
    /// Applies the settings in json, keeping the ones it doesn't have, and saves them all. Returns
    /// false if they couldn't be saved; they apply until the next restart anyway.
    [[nodiscard]] bool update(JsonObjectConst json);
    [[nodiscard]] SystemSettings get() const;
    /// Changes with every update(), so the loop can tell when to apply the settings.
    [[nodiscard]] uint32_t revision() const { return _revision; }

    /// Writes {config, limits} for the web UI: the settings, and the ranges it may pick from.
    void describe(JsonObject out) const;

private:
    const char* _filePath;
    // Held by update() until the file is written, so that the latest settings are also the last ones
    // saved. Always taken before _mutex and Storage's own
    std::mutex _updating;
    // Only held to copy the settings, never while writing: get() is called by the loop task
    mutable std::mutex _mutex;
    SystemSettings _settings;
    std::atomic<uint32_t> _revision{0};
};

#endif
