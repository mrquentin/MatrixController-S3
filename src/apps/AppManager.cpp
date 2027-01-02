#include "apps/AppManager.h"

#include <algorithm>
#include <cstring>
#include <Arduino.h>
#include "Log.h"
#include "Storage.h"
#include "apps/CrashGuard.h"
#include "apps/FactoryApps.h"
#include "apps/PsramJson.h"
#include "display/Text.h"

// Settings file: {"active": "clock", "apps": {"clock": {...settings}, "text": {...}}, "sources": {"text": "owner/name"},
//   "rotation": {"enabled": true, "apps": [{"id": "clock", "seconds": 30}, ...]}}
// Registry: {"factory": ["text", ...], "files": 12, "repositories": ["owner/name"],
//   "apps": [{"id", "file", "source", "trial", "crashes", "previous": {"file", "version", "config"}}]}

#ifndef APPS_GITHUB_REPO
#define APPS_GITHUB_REPO ""
#endif

namespace {
    constexpr size_t MaxInstalled = 16;
    constexpr size_t MaxRepositories = 8;
    // The settings of all apps share a file, which Storage reads up to 32 KB of
    constexpr size_t MaxConfigSize = 1500;
    constexpr size_t MaxSettingsSize = 30 * 1024;
    /// Left free for settings, and for LittleFS to work with
    constexpr size_t ReservedStorage = 512 * 1024;
    /// What loading an app and the live view need at most. Apps that aren't shown make room for it
    constexpr size_t WantedMemory = 1000 * 1024;

    constexpr int MaxFailures = 3;
    constexpr int MaxCrashes = 2;
    /// An updated app that was shown for this long works
    constexpr uint32_t ProvenAfterMs = 60 * 1000;
    /// One that crashed the board has to do so for longer, or a crash every few minutes would go on forever
    constexpr uint32_t TrustedAfterMs = 60 * 60 * 1000;
    constexpr uint32_t MemoryRetryMs = 5000;

    constexpr uint32_t MinTurnSeconds = 5;
    constexpr uint32_t MaxTurnSeconds = 60 * 60;
    constexpr uint32_t DefaultTurnSeconds = 30;

    /// A package in memory
    struct Package {
        const uint8_t* data = nullptr;
        size_t size = 0;
        std::unique_ptr<uint8_t, decltype(&free)> owned{nullptr, &free};
    };

    const FactoryApp* factoryApp(const std::string_view id) {
        for (const FactoryApp* app = FactoryApps::All; app->id; ++app) {
            if (id == app->id) return app;
        }
        return nullptr;
    }

    Package readPackage(const std::string& id, const std::string& file, const size_t maxSize = AppPackage::MaxSize) {
        Package package;
        if (!file.empty()) {
            package.owned.reset(Storage::loadFile(file.c_str(), maxSize, package.size));
            package.data = package.owned.get();
        } else if (const FactoryApp* app = factoryApp(id)) {
            package.data = app->data;
            package.size = app->size;
        }
        return package;
    }

    /// The defaults, with the saved values of the settings that the app has
    void fillConfig(const AppManifest& manifest, const JsonObjectConst saved, JsonDocument& config) {
        config.clear();
        for (const JsonObjectConst field : manifest.settings["schema"].as<JsonArrayConst>()) {
            const char* key = field["key"];
            config[key] = saved[key].isNull() ? manifest.settings["config"][key] : saved[key];
        }
    }

    /// "/app-ID-SOURCE-NUMBER.tar". SOURCE is a hash, by which recoverRegistry() knows whose app it is
    uint32_t hashOf(const std::string_view source) {
        uint32_t hash = 2166136261u;
        for (const char c : source) hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
        return hash;
    }
    std::string packageFile(const std::string& id, const std::string& source, const uint32_t number) {
        char file[72];
        snprintf(file, sizeof(file), "/app-%s-%08x-%u.tar", id.c_str(), static_cast<unsigned>(hashOf(source)), static_cast<unsigned>(number));
        return file;
    }
    uint32_t numberOf(const std::string& file) {
        return static_cast<uint32_t>(strtoul(file.c_str() + file.rfind('-') + 1, nullptr, 10));
    }

    bool contains(const std::vector<std::string>& list, const std::string_view text) {
        return std::find(list.begin(), list.end(), text) != list.end();
    }
}

AppManager::Entry::Entry() : config(PsramJson::allocator()) {
    manifest.settings = JsonDocument(PsramJson::allocator());
}

AppManager::AppManager(const char* settingsFile, const char* registryFile)
    : _settingsFile(settingsFile), _registryFile(registryFile), _settings(PsramJson::allocator()), _sources(PsramJson::allocator()) {}

void AppManager::add(App& app) {
    auto entry = std::make_unique<Entry>();
    entry->builtIn = &app;
    _entries.push_back(std::move(entry));
}

// ---- Start-up ----

void AppManager::begin() {
    std::lock_guard changing(_changing);

    JsonDocument doc(PsramJson::allocator());
    if (!Storage::load(_settingsFile, doc)) doc.clear();
    _settings.set(doc["apps"].as<JsonObjectConst>());
    if (_settings.isNull()) _settings.to<JsonObject>();
    _sources.set(doc["sources"].as<JsonObjectConst>());
    if (_sources.isNull()) _sources.to<JsonObject>();
    for (const auto& entry : _entries) {
        AppSettings settings = AppSettings::write(_settings[entry->id()].as<JsonObjectConst>());
        entry->builtIn->settings(settings);
    }

    // Storage sets one aside that it can't read. It's still there if the power went before there was a new one
    const bool hadRegistry = Storage::exists(_registryFile) || Storage::exists((std::string(_registryFile) + ".bad").c_str());
    loadRegistry();
    if (hadRegistry && _factoryInstalled.empty() && _entries.size() == 1) recoverRegistry();
    const bool registrySaved = installFactoryApps();
    if (const std::string crashed = CrashGuard::takeCrashed(); !crashed.empty()) {
        if (Entry* entry = find(crashed); entry && !entry->builtIn) {
            LOGF("Apps: the controller crashed while %s was running\n", crashed.c_str());
            ++entry->crashes;
            // A crash loop has to end even if this one can't be saved
            if (!saveRegistry()) entry->crashes = MaxCrashes;
        }
    }
    for (const auto& entry : _entries) {
        if (entry->crashes < MaxCrashes) continue;
        entry->problem = "It crashed the controller";
        if (entry->onTrial && entry->previous) _toRollBack = entry->id();
    }
    // Without a registry, the packages are all there is to tell what was installed
    if (registrySaved) deleteUnusedPackages();

    std::lock_guard lock(_mutex);
    Entry* active = find(doc["active"] | "");
    if (!active && !_entries.empty()) active = _entries.front().get();
    switchTo(active);
    applyRotation(doc["rotation"]);
}

void AppManager::loadRegistry() {
    JsonDocument doc(PsramJson::allocator());
    if (!Storage::load(_registryFile, doc)) return;

    for (const JsonVariantConst id : doc["factory"].as<JsonArrayConst>()) _factoryInstalled.emplace_back(id | "");
    for (const JsonVariantConst name : doc["repositories"].as<JsonArrayConst>()) _repositories.emplace_back(name | "");
    _lastFile = doc["files"] | 0u;
    for (const JsonObjectConst saved : doc["apps"].as<JsonArrayConst>()) {
        auto entry = std::make_unique<Entry>();
        const std::string id = saved["id"] | "";
        entry->file = saved["file"] | "";
        entry->source = saved["source"] | "";
        entry->onTrial = saved["trial"] | false;
        entry->crashes = saved["crashes"] | 0;
        const JsonObjectConst previous = saved["previous"];
        if (!previous.isNull()) {
            entry->previous = std::make_unique<Previous>();
            entry->previous->file = previous["file"] | "";
            entry->previous->version = previous["version"] | "";
            entry->previous->config.set(previous["config"]);
        }

        const Package package = readPackage(id, entry->file, AppPackage::MaxManifestSize);
        const char* problem = package.data ? AppPackage::readManifest(package.data, package.size, entry->manifest)
                                           : "Its package is missing";
        // Still listed, so that it can be removed or installed again
        if (problem) {
            LOGF("Apps: can't use %s: %s\n", id.c_str(), problem);
            // Whatever could be read of it may be wrong
            AppManifest unknown;
            unknown.id = unknown.name = id;
            unknown.settings["schema"].to<JsonArray>();
            entry->manifest = std::move(unknown);
            entry->problem = problem;
            entry->broken = true;
        }
        fillConfig(entry->manifest, settingsOf(id, entry->source), entry->config);
        _entries.push_back(std::move(entry));
    }
}

void AppManager::recoverRegistry() {
    LOGF("Apps: the list of installed apps can't be read, looking for their packages\n");
    for (const std::string& file : Storage::listFiles("app-")) {
        if (file.size() < 4 || file.compare(file.size() - 4, 4, ".tar") != 0) continue;
        const uint32_t number = numberOf(file);
        auto entry = std::make_unique<Entry>();
        const Package package = readPackage({}, file, AppPackage::MaxManifestSize);
        if (!package.data || AppPackage::readManifest(package.data, package.size, entry->manifest)) continue;
        _lastFile = std::max(_lastFile, number);
        const std::string id = entry->manifest.id;
        if (const Entry* known = find(id)) {
            if (known->builtIn || numberOf(known->file) > number) continue;
            _entries.erase(std::find_if(_entries.begin(), _entries.end(), [known](const auto& other) { return other.get() == known; }));
        }
        entry->file = file;
        // One whose source isn't known gets no updates, and no settings
        for (const char* source : {_sources[id] | "", APPS_GITHUB_REPO}) {
            if (file == packageFile(id, source, number)) entry->source = source;
        }
        fillConfig(entry->manifest, settingsOf(id, entry->source), entry->config);
        _entries.push_back(std::move(entry));
    }
}

bool AppManager::installFactoryApps() {
    bool changed = false;
    for (const FactoryApp* app = FactoryApps::All; app->id; ++app) {
        if (contains(_factoryInstalled, app->id)) continue;
        if (!find(app->id)) {
            auto entry = std::make_unique<Entry>();
            if (const char* problem = AppPackage::readManifest(app->data, app->size, entry->manifest)) {
                LOGF("Apps: can't use the firmware's %s: %s\n", app->id, problem);
                continue;
            }
            entry->source = APPS_GITHUB_REPO;
            const std::string file = packageFile(app->id, entry->source, ++_lastFile);
            // Without storage it runs from the firmware, until the next start tries again
            if (Storage::saveFile(file.c_str(), app->data, app->size)) entry->file = file;
            fillConfig(entry->manifest, settingsOf(app->id, entry->source), entry->config);
            const bool saved = !entry->file.empty();
            _entries.push_back(std::move(entry));
            if (!saved) continue;
        }
        _factoryInstalled.emplace_back(app->id);
        changed = true;
    }
    if (!changed || saveRegistry()) return true;
    LOGF("Apps: the installed apps couldn't be saved\n");
    return false;
}

void AppManager::deleteUnusedPackages() {
    for (const std::string& file : Storage::listFiles("app-")) {
        const bool used = std::any_of(_entries.begin(), _entries.end(), [&file](const auto& entry) {
            return entry->file == file || (entry->previous && entry->previous->file == file);
        });
        if (!used) Storage::removeFile(file.c_str());
    }
}

// ---- Drawing ----

AppManager::Entry* AppManager::shown() const {
    if (_active && !_active->builtIn && !_allowed) return _entries.front().get();
    return _active;
}

bool AppManager::step(const uint32_t nowMs) {
    std::lock_guard lock(_mutex);

    bool cameIn = false;
    for (const AppNetwork::Answer& answer : _network.takeAnswers()) {
        for (const auto& entry : _entries) {
            if (!entry->program || entry->token != answer.app) continue;
            cameIn = true;
            if (!entry->program->answer(answer.request, answer.status, answer.content ? &answer.content->doc : nullptr)) failed(*entry, entry->program->problem());
        }
    }

    rotate(nowMs);
    Entry* entry = shown();
    if (!entry || !entry->problem.empty()) return cameIn;
    if (!_showing && entry == _active) show(*entry);
    if (!entry->program) return cameIn;
    if (!entry->program->step(nowMs)) failed(*entry, entry->program->problem());
    return cameIn;
}

void AppManager::proveItself(Entry& entry, const uint32_t nowMs) {
    // Not the time it was away, or that something else held up the panel
    entry.ranMs += std::min<uint32_t>(nowMs - entry.lastFrameMs, 100);
    entry.lastFrameMs = nowMs;
    if (entry.ranMs > ProvenAfterMs) {
        _registryChanged |= entry.onTrial;
        entry.onTrial = false;
        entry.failures = 0;
    }
    if (entry.ranMs > TrustedAfterMs) {
        _registryChanged |= entry.crashes > 0;
        entry.crashes = 0;
    }
}

void AppManager::render(IDisplay& display, const uint32_t nowMs) {
    step(nowMs);
    bool settle;
    {
        std::lock_guard lock(_mutex);
        display.clear();
        Entry* entry = shown();
        if (!entry) {
            drawText(display, 1, 1, "No app", Colors::White);
        } else if (entry->builtIn) {
            entry->builtIn->render(display, nowMs);
        }
        // One that fails is started again right away, so the panel doesn't go dark. Ends when it's given up on
        while (entry && !entry->builtIn && entry->problem.empty()) {
            if (!_showing) show(*entry);
            if (entry->waiting) break;
            if (!entry->program) continue;
            if (entry->program->render(display, nowMs)) {
                proveItself(*entry, nowMs);
                break;
            }
            failed(*entry, entry->program->problem());
            display.clear();
        }
        if (entry && (!entry->problem.empty() || entry->waiting)) drawProblem(display, *entry);
        display.present();
        settle = _registryChanged || !_toRollBack.empty();
    }
    if (settle) settleTrials();
}

void AppManager::drawProblem(IDisplay& display, const Entry& entry) const {
    if (entry.waiting) {
        drawLines(display, {{entry.name(), Colors::White}, {"Waiting for memory", Colors::Gray}});
        return;
    }
    drawLines(display, {{entry.name(), Colors::White}, {"has stopped", Colors::White}, {"See Apps in the", Colors::Gray}, {"web UI", Colors::Gray}});
}

void AppManager::settleTrials() {
    // Something else is being changed and saved: next time, rather than waiting for it
    std::unique_lock changing(_changing, std::try_to_lock);
    if (!changing) return;
    std::string id;
    {
        std::lock_guard lock(_mutex);
        id.swap(_toRollBack);
        _registryChanged = false;
    }
    if (id.empty()) {
        if (!saveRegistry()) LOGF("Apps: couldn't save that the app works\n");
        return;
    }
    changing.unlock();
    LOGF("Apps: %s doesn't work, going back to its previous version\n", id.c_str());
    if (const char* problem = rollBack(id)) LOGF("Apps: %s\n", problem);
}

// ---- Running installed apps ----

AppManager::Entry* AppManager::find(const std::string_view id) const {
    for (const auto& entry : _entries) {
        if (id == entry->id()) return entry.get();
    }
    return nullptr;
}

void AppManager::makeRoom(const Entry& keep) {
    while (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < WantedMemory) {
        Entry* oldest = nullptr;
        for (const auto& entry : _entries) {
            if (!entry->program || entry.get() == &keep || entry.get() == _active) continue;
            if (!oldest || static_cast<int32_t>(entry->shownMs - oldest->shownMs) < 0) oldest = entry.get();
        }
        if (!oldest) return;
        stop(*oldest);
    }
}

bool AppManager::start(Entry& entry) {
    if (entry.waiting && static_cast<int32_t>(millis() - entry.retryMs) < 0) return false;
    entry.waiting = false;
    makeRoom(entry);
    const Package package = readPackage(entry.id(), entry.file);
    AppManifest manifest;
    AppPackage::Code code;
    const char* problem = package.data ? AppPackage::read(package.data, package.size, manifest, code) : "Its package can't be read";
    if ((!package.data && package.size > 0) || problem == AppPackage::NotEnoughMemory) {
        entry.waiting = true;
        entry.retryMs = millis() + MemoryRetryMs;
        return false;
    }
    if (problem) {
        entry.problem = problem;
        entry.broken = true;
        return false;
    }

    const uint32_t token = ++_lastToken;
    std::string reason;
    bool outOfMemory = false;
    entry.token = token;
    entry.program = WasmApp::load(entry.id(), code, [this, &entry, token](const char* request, const size_t length) {
        return _network.ask(token, request, length, [&entry](const std::string& url) {
            const AppPermissions& permissions = entry.manifest.permissions;
            return permissions.allows(url, permissions.lan.empty() ? "" : entry.config[permissions.lan] | "");
        });
    }, reason, outOfMemory);
    if (!entry.program && outOfMemory) {
        entry.waiting = true;
        entry.retryMs = millis() + MemoryRetryMs;
        return false;
    }
    if (!entry.program) {
        failed(entry, reason);
        return false;
    }
    entry.shownMs = millis();
    return configure(entry, settingsOf(entry.manifest.id, entry.source));
}

void AppManager::stop(Entry& entry) {
    if (!entry.program) return;
    _network.forget(entry.token);
    entry.program.reset();
    if (&entry == _active) _showing = false;
}

void AppManager::failed(Entry& entry, const std::string& reason) {
    const std::string kept = reason;  // may belong to the program
    stop(entry);
    entry.ranMs = 0;
    if (++entry.failures < MaxFailures) return;
    entry.problem = kept;
    if (entry.onTrial && entry.previous) _toRollBack = entry.id();
}

void AppManager::show(Entry& entry) {
    if (entry.builtIn) {
        entry.builtIn->activate();
    } else {
        if (!entry.program && !start(entry)) return;
        entry.shownMs = entry.lastFrameMs = millis();
        if (!entry.program->activate()) return failed(entry, entry.program->problem());
    }
    _showing = true;
}

void AppManager::rotate(const uint32_t nowMs) {
    if (!_rotating || !_allowed || !_active) return;
    const auto turn = std::find_if(_rotation.begin(), _rotation.end(), [this](const Turn& other) { return other.id == _active->id(); });
    // One that can't be shown, or isn't part of it, makes way at once
    if (turn != _rotation.end() && _active->problem.empty() && !_active->waiting) {
        if (!_turnStarted) {
            _turnStarted = true;
            _turnStartedMs = nowMs;
        }
        if (nowMs - _turnStartedMs < turn->seconds * 1000) return;
    }
    // From the one after it, or from the first
    const size_t next = turn == _rotation.end() ? 0 : turn - _rotation.begin() + 1;
    for (size_t i = 0; i < _rotation.size(); ++i) {
        Entry* entry = find(_rotation[(next + i) % _rotation.size()].id);
        if (!entry || entry == _active || !entry->problem.empty()) continue;
        if (entry->waiting && static_cast<int32_t>(millis() - entry->retryMs) < 0) continue;
        switchTo(entry);
        return;
    }
    // Nobody else can be shown, so it stays until somebody can
}

void AppManager::switchTo(Entry* entry) {
    _turnStarted = false;
    if (entry == _active) return;
    if (_active && _showing) {
        if (_active->builtIn) _active->builtIn->deactivate();
        else if (!_active->program->deactivate()) failed(*_active, _active->program->problem());
    }
    _active = entry;
    // The next frame starts it, as loading an app takes a moment
    _showing = false;
    if (_active) LOGF("Active app: %s\n", _active->id());
}

JsonObjectConst AppManager::settingsOf(const std::string& id, const std::string& source) const {
    // Firmware from before there were packages didn't note a source: its apps are the official ones now
    if (source != (_sources[id] | APPS_GITHUB_REPO)) return {};
    return _settings[id];
}

void AppManager::setSettings(const std::string& id, const std::string& source, const JsonObjectConst config) {
    _settings[id].set(config);
    _sources[id] = source;
}

bool AppManager::configure(Entry& entry, const JsonObjectConst changes) {
    JsonDocument applied(PsramJson::allocator());
    if (!entry.program->configure(changes, applied)) {
        failed(entry, entry.program->problem());
        return false;
    }
    // Only what it declares, and as plain values
    JsonDocument config(PsramJson::allocator());
    for (const JsonObjectConst field : entry.manifest.settings["schema"].as<JsonArrayConst>()) {
        const char* key = field["key"];
        const JsonVariantConst value = applied[key];
        if (value.is<JsonObjectConst>() || value.is<JsonArrayConst>()) continue;
        config[key] = value;
    }
    // The network address is a permission that the user gives by typing it in. The app may clean that up in
    // one way only, so that it can't make up another one
    const std::string& lan = entry.manifest.permissions.lan;
    if (!lan.empty()) {
        const std::string_view host = config[lan] | "";
        if (host != (entry.config[lan] | "") && host != (changes[lan] | "") && host != AppPackage::hostName(changes[lan] | "")) {
            failed(entry, "It changed its network address by itself");
            return false;
        }
    }
    if (measureJson(config) > MaxConfigSize) {
        failed(entry, "Its settings are too large");
        return false;
    }
    entry.config.set(config);
    return true;
}

// ---- Changes from the web UI ----

AppManager::Result AppManager::activate(const std::string_view id) {
    std::lock_guard changing(_changing);
    bool recovered = false;
    {
        std::lock_guard lock(_mutex);
        Entry* entry = find(id);
        if (!entry) return Result::UnknownApp;
        if (!entry->builtIn) {
            recovered = entry->crashes > 0;
            if (!entry->broken) entry->problem.clear();
            entry->failures = 0;
            entry->crashes = 0;
            entry->waiting = false;
            if (_toRollBack == id) _toRollBack.clear();
        }
        _rotating = false;
        switchTo(entry);
    }
    if (recovered && !saveRegistry()) LOGF("Apps: couldn't save the installed apps\n");
    return saveSettings() ? Result::Ok : Result::NotSaved;
}

void AppManager::applyRotation(const JsonObjectConst changes) {
    if (const JsonArrayConst apps = changes["apps"]; !apps.isNull()) {
        _rotation.clear();
        for (const JsonObjectConst app : apps) {
            const std::string id = app["id"] | "";
            const bool known = std::any_of(_rotation.begin(), _rotation.end(), [&id](const Turn& turn) { return turn.id == id; });
            if (known || !find(id)) continue;
            _rotation.push_back({id, std::clamp(app["seconds"] | DefaultTurnSeconds, MinTurnSeconds, MaxTurnSeconds)});
        }
    }
    const bool wasRotating = _rotating;
    _rotating = (changes["enabled"] | _rotating) && _rotation.size() > 1;
    // The app that is shown gets a whole turn
    if (!wasRotating) _turnStarted = false;
}

void AppManager::writeRotation(JsonObject out) const {
    out["enabled"] = _rotating;
    JsonArray apps = out["apps"].to<JsonArray>();
    for (const Turn& turn : _rotation) {
        JsonObject app = apps.add<JsonObject>();
        app["id"] = turn.id;
        app["seconds"] = turn.seconds;
    }
}

AppManager::Result AppManager::setRotation(const JsonObjectConst changes, JsonObject result) {
    std::lock_guard changing(_changing);
    {
        std::lock_guard lock(_mutex);
        applyRotation(changes);
        writeRotation(result);
    }
    return saveSettings() ? Result::Ok : Result::NotSaved;
}

AppManager::Result AppManager::setConfig(const std::string_view id, const JsonObjectConst config, JsonObject result,
                                         const char* source) {
    std::lock_guard changing(_changing);
    {
        std::lock_guard lock(_mutex);
        Entry* entry = find(id);
        if (!entry) return Result::UnknownApp;
        if (entry->builtIn) {
            AppSettings changes = AppSettings::write(config);
            entry->builtIn->settings(changes);
            AppSettings applied = AppSettings::read(result);
            entry->builtIn->settings(applied);
            _settings[id].set(result);
        } else {
            if (source && entry->source != source) return Result::UnknownApp;
            if (!_allowed) return Result::NotYet;
            if (entry->broken) return Result::Failed;
            if (entry->problem.empty()) {
                if ((!entry->program && !start(*entry)) || !configure(*entry, config)) return Result::Failed;
            } else {
                // Not started with the old settings first, as those may be what stops it
                const std::string key(id), problem = entry->problem;
                JsonDocument before(PsramJson::allocator()), merged(PsramJson::allocator());
                before.set(settingsOf(key, entry->source));
                merged.set(before);
                for (const JsonPairConst change : config) merged[change.key()] = change.value();
                setSettings(key, entry->source, merged.as<JsonObjectConst>());
                entry->problem.clear();
                entry->failures = 0;
                if (!start(*entry)) {
                    setSettings(key, entry->source, before.as<JsonObjectConst>());
                    stop(*entry);
                    entry->waiting = false;
                    entry->problem = problem;
                    return Result::Failed;
                }
                entry->crashes = 0;
                _registryChanged = true;
                if (_toRollBack == id) _toRollBack.clear();
            }
            result.set(entry->config.as<JsonObjectConst>());
            setSettings(std::string(id), entry->source, entry->config.as<JsonObjectConst>());
        }
    }
    return saveSettings() ? Result::Ok : Result::NotSaved;
}

void AppManager::refresh(const std::string_view id) {
    std::lock_guard lock(_mutex);
    Entry* entry = find(id);
    if (entry && entry->program && !entry->program->refresh()) failed(*entry, entry->program->problem());
}

std::unique_ptr<AppManager::Entry> AppManager::exchange(const std::string_view id, std::unique_ptr<Entry> next,
                                                        const JsonDocument* settings) {
    std::lock_guard lock(_mutex);
    const std::string key(id);
    const auto place = std::find_if(_entries.begin(), _entries.end(), [&key](const auto& entry) { return key == entry->id(); });
    const bool wasActive = place != _entries.end() && place->get() == _active;
    if (place != _entries.end()) stop(**place);

    if (settings && next) setSettings(key, next->source, settings->as<JsonObjectConst>());
    if (next) fillConfig(next->manifest, settingsOf(key, next->source), next->config);

    std::unique_ptr<Entry> old;
    Entry* active = next.get();
    if (place == _entries.end()) {
        if (next) _entries.push_back(std::move(next));
    } else {
        old = std::move(*place);
        if (next) *place = std::move(next);
        else _entries.erase(place);
    }
    if (wasActive) {
        // Not switchTo(), which would talk to the program that's gone
        _active = active ? active : _entries.front().get();
        _showing = false;
    }
    return old;
}

const char* AppManager::install(const uint8_t* data, const size_t size, const std::string& source) {
    auto next = std::make_unique<Entry>();
    AppPackage::Code code;
    if (const char* problem = AppPackage::read(data, size, next->manifest, code)) return problem;
    if (!_allowed) return "Wait half a minute: the new firmware is still being tried out";
    const std::string id = next->manifest.id;

    std::lock_guard changing(_changing);
    std::string oldFile;
    {
        std::lock_guard lock(_mutex);
        const Entry* current = find(id);
        if (current && current->builtIn) return "This app is part of the firmware";
        const size_t installed = std::count_if(_entries.begin(), _entries.end(), [](const auto& entry) { return !entry->builtIn; });
        if (!current && installed >= MaxInstalled) return "Too many apps are installed, remove one first";

        // Tried before anything is changed. It can't reach the network yet
        makeRoom(*next);
        std::string reason;
        bool outOfMemory = false;
        // Under another name: if this crashes the board, the installed version isn't to blame
        if (!WasmApp::load(("new " + id).c_str(), code, [](const char*, size_t) { return 0; }, reason, outOfMemory)) {
            LOGF("Apps: %s wasn't installed: %s\n", id.c_str(), reason.c_str());
            return outOfMemory ? "Not enough memory to try the app, show the clock and try again" : "The app doesn't start on this controller";
        }
        if (current) oldFile = current->file;
    }

    // Previous versions only stay for as long as there is room for them
    while (Storage::freeBytes() < size + ReservedStorage) {
        {
            std::lock_guard lock(_mutex);
            const auto droppable = std::find_if(_entries.begin(), _entries.end(), [](const auto& entry) { return entry->previous && !entry->onTrial; });
            if (droppable == _entries.end()) return "Not enough storage, remove an app first";
            (*droppable)->previous.reset();
        }
        if (!saveRegistry()) return "Couldn't be saved, see the Status page";
        deleteUnusedPackages();
    }

    const std::string file = packageFile(id, source, ++_lastFile);
    if (!Storage::saveFile(file.c_str(), data, size)) return "Couldn't be saved, see the Status page";
    next->file = file;
    next->source = source;

    {
        std::lock_guard lock(_mutex);
        const Entry* current = find(id);
        // Without a package of its own there is nothing to go back to, nor from one that doesn't run
        if (current && current->source == source && !current->file.empty() && current->problem.empty()) {
            next->onTrial = true;
            next->previous = std::make_unique<Previous>();
            next->previous->file = current->file;
            next->previous->version = current->manifest.version;
            next->previous->config.set(current->config);
        }
    }
    std::unique_ptr<Entry> old = exchange(id, std::move(next), nullptr);
    if (!saveRegistry()) {
        // The file still says the old one is installed
        exchange(id, std::move(old), nullptr);
        deleteUnusedPackages();
        return "Couldn't be saved, see the Status page";
    }
    {
        // Those from another repository. If this isn't saved, they still aren't passed on: see settingsOf()
        std::lock_guard lock(_mutex);
        if (settingsOf(id, source).isNull()) {
            _settings.remove(id);
            _sources[id] = source;
        }
    }
    if (!saveSettings()) LOGF("Apps: couldn't save the settings\n");
    deleteUnusedPackages();
    LOGF("Apps: installed %s\n", id.c_str());
    return nullptr;
}

const char* AppManager::rollBack(const std::string_view idView) {
    const std::string id(idView);
    std::lock_guard changing(_changing);
    auto next = std::make_unique<Entry>();
    JsonDocument settings(PsramJson::allocator());
    {
        std::lock_guard lock(_mutex);
        const Entry* current = find(id);
        if (!current || !current->previous) return "There is no previous version";
        next->file = current->previous->file;
        next->source = current->source;
        settings.set(current->previous->config);
    }
    const Package package = readPackage(id, next->file, AppPackage::MaxManifestSize);
    if (!package.data || AppPackage::readManifest(package.data, package.size, next->manifest)) return "The previous version can't be read";

    JsonDocument newerSettings(PsramJson::allocator());
    newerSettings.set(_settings[id]);
    std::unique_ptr<Entry> old = exchange(id, std::move(next), &settings);
    // The settings first: the newer version reads the older ones, but maybe not the other way round
    if (!saveSettings() || !saveRegistry()) {
        exchange(id, std::move(old), &newerSettings);
        if (!saveSettings()) LOGF("Apps: couldn't save the settings\n");
        return "Couldn't be saved, see the Status page";
    }
    deleteUnusedPackages();
    return nullptr;
}

const char* AppManager::remove(const std::string_view idView, const bool withSettings) {
    const std::string id(idView);
    std::lock_guard changing(_changing);
    std::unique_ptr<Entry> old;
    size_t position;
    bool wasActive;
    {
        std::lock_guard lock(_mutex);
        const auto place = std::find_if(_entries.begin(), _entries.end(), [&id](const auto& entry) { return id == entry->id(); });
        if (place == _entries.end()) return "unknown app";
        if ((*place)->builtIn) return "This app is part of the firmware";
        position = place - _entries.begin();
        wasActive = place->get() == _active;
        stop(**place);
        old = std::move(*place);
        _entries.erase(place);
        if (wasActive) {
            _active = _entries.front().get();
            _showing = false;
            _turnStarted = false;
        }
    }
    if (!saveRegistry()) {
        std::lock_guard lock(_mutex);
        Entry* restored = old.get();
        _entries.insert(_entries.begin() + static_cast<std::ptrdiff_t>(position), std::move(old));
        if (wasActive) {
            _active = restored;
            _showing = false;
        }
        return "Couldn't be saved, see the Status page";
    }
    {
        std::lock_guard lock(_mutex);
        // Also if there are none for it, or only another repository's
        if (withSettings || settingsOf(id, old->source).isNull()) {
            _settings.remove(id);
            _sources.remove(id);
        } else {
            _sources[id] = old->source;
        }
        _rotation.erase(std::remove_if(_rotation.begin(), _rotation.end(), [&id](const Turn& turn) { return turn.id == id; }), _rotation.end());
        applyRotation({});  // it may have been one of the last two
    }
    if (!saveSettings()) LOGF("Apps: couldn't save the settings\n");
    deleteUnusedPackages();
    LOGF("Apps: removed %s\n", id.c_str());
    return nullptr;
}

std::vector<std::string> AppManager::repositories() {
    std::lock_guard lock(_mutex);
    return _repositories;
}

const char* AppManager::addRepository(const std::string& name) {
    std::lock_guard changing(_changing);
    {
        std::lock_guard lock(_mutex);
        if (name == APPS_GITHUB_REPO || contains(_repositories, name)) return "This repository is in the list already";
        if (_repositories.size() >= MaxRepositories) return "Too many repositories, remove one first";
        _repositories.push_back(name);
    }
    if (saveRegistry()) return nullptr;
    std::lock_guard lock(_mutex);
    _repositories.pop_back();
    return "Couldn't be saved, see the Status page";
}

const char* AppManager::removeRepository(const std::string& name) {
    std::lock_guard changing(_changing);
    {
        std::lock_guard lock(_mutex);
        const auto place = std::find(_repositories.begin(), _repositories.end(), name);
        if (place == _repositories.end()) return "unknown repository";
        _repositories.erase(place);
    }
    if (saveRegistry()) return nullptr;
    std::lock_guard lock(_mutex);
    _repositories.push_back(name);
    return "Couldn't be saved, see the Status page";
}

// ---- Describing and saving ----

void AppManager::describe(JsonObject out) {
    std::lock_guard lock(_mutex);

    out["active"] = _active ? _active->id() : nullptr;
    writeRotation(out["rotation"].to<JsonObject>());
    JsonArray list = out["apps"].to<JsonArray>();
    for (const auto& app : _entries) {
        JsonObject entry = list.add<JsonObject>();
        entry["id"] = app->id();
        entry["name"] = app->name();
        if (app->builtIn) {
            AppSettings schema = AppSettings::describe(entry["schema"].to<JsonArray>());
            app->builtIn->settings(schema);
            AppSettings values = AppSettings::read(entry["config"].to<JsonObject>());
            app->builtIn->settings(values);
            continue;
        }
        entry["schema"] = app->manifest.settings["schema"];
        entry["config"].to<JsonObject>().set(app->config.as<JsonObjectConst>());
        JsonObject package = entry["package"].to<JsonObject>();
        package["version"] = app->manifest.version;
        package["description"] = app->manifest.description;
        package["icon"] = app->manifest.icon;
        package["tint"] = app->manifest.tint;
        package["source"] = app->source;
        app->manifest.permissions.write(package["permissions"].to<JsonObject>());
        if (app->previous) package["previousVersion"] = app->previous->version;
        if (!app->problem.empty()) package["problem"] = app->problem;
    }
}

std::string AppManager::activeId() {
    std::lock_guard lock(_mutex);
    return _active ? _active->id() : "";
}

void AppManager::describeActive(JsonObject out) {
    std::lock_guard lock(_mutex);
    out["active"] = _active ? _active->id() : nullptr;
    out["rotating"] = _rotating;
}

void AppManager::snapshotSettings(JsonDocument& doc) const {
    doc["active"] = _active ? _active->id() : nullptr;
    writeRotation(doc["rotation"].to<JsonObject>());
    JsonObject apps = doc["apps"].to<JsonObject>();
    apps.set(_settings.as<JsonObjectConst>());
    for (const auto& entry : _entries) {
        if (!entry->builtIn) continue;
        AppSettings values = AppSettings::read(apps[entry->id()].to<JsonObject>());
        entry->builtIn->settings(values);
    }
    doc["sources"] = _sources;
    // The apps that were removed go first when there are too many settings to keep
    for (const JsonPairConst saved : _settings.as<JsonObjectConst>()) {
        if (measureJson(doc) <= MaxSettingsSize) break;
        if (find(saved.key().c_str())) continue;
        apps.remove(saved.key());
        doc["sources"].remove(saved.key());
    }
}

void AppManager::snapshotRegistry(JsonDocument& doc) const {
    JsonArray factory = doc["factory"].to<JsonArray>();
    for (const std::string& id : _factoryInstalled) factory.add(id);
    JsonArray repositories = doc["repositories"].to<JsonArray>();
    for (const std::string& name : _repositories) repositories.add(name);
    doc["files"] = _lastFile;
    JsonArray apps = doc["apps"].to<JsonArray>();
    for (const auto& entry : _entries) {
        // One that runs from the firmware is tried again at the next start
        if (entry->builtIn || entry->file.empty()) continue;
        JsonObject saved = apps.add<JsonObject>();
        saved["id"] = entry->id();
        saved["file"] = entry->file;
        saved["source"] = entry->source;
        if (entry->onTrial) saved["trial"] = true;
        if (entry->crashes > 0) saved["crashes"] = entry->crashes;
        if (!entry->previous) continue;
        saved["previous"]["file"] = entry->previous->file;
        saved["previous"]["version"] = entry->previous->version;
        saved["previous"]["config"] = entry->previous->config;
    }
}

bool AppManager::saveSettings() {
    JsonDocument doc(PsramJson::allocator());
    {
        std::lock_guard lock(_mutex);
        snapshotSettings(doc);
    }
    return Storage::save(_settingsFile, doc);
}

bool AppManager::saveRegistry() {
    JsonDocument doc(PsramJson::allocator());
    {
        std::lock_guard lock(_mutex);
        snapshotRegistry(doc);
    }
    return Storage::save(_registryFile, doc);
}
