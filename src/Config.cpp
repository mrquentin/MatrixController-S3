#include "Config.h"

#include "Storage.h"

Config::Config(const char* filePath) : _filePath(filePath) {}

void Config::load() {
    JsonDocument doc;
    if (!Storage::load(_filePath, doc)) doc.clear();

    SystemSettings settings;
    readSettings(settings, doc.as<JsonObjectConst>());
    std::lock_guard lock(_mutex);
    _settings = settings;
}

bool Config::update(const JsonObjectConst json) {
    std::lock_guard updating(_updating);
    JsonDocument doc;
    {
        std::lock_guard lock(_mutex);
        readSettings(_settings, json);
        writeSettings(_settings, doc.to<JsonObject>());
    }
    ++_revision;
    return Storage::save(_filePath, doc);
}

SystemSettings Config::get() const {
    std::lock_guard lock(_mutex);
    return _settings;
}

void Config::describe(const JsonObject out) const {
    writeSettings(get(), out["config"].to<JsonObject>());

    const JsonObject limits = out["limits"].to<JsonObject>();
    limits["panelWidth"] = PanelWidth;
    limits["panelHeight"] = PanelHeight;
    limits["maxBrightness"] = MaxBrightness;
}
