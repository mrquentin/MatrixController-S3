#pragma once

#ifndef _APPMANAGER_h
#define _APPMANAGER_h

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>
#include <ArduinoJson.h>
#include "apps/App.h"
#include "apps/AppNetwork.h"
#include "apps/AppPackage.h"
#include "apps/WasmApp.h"
#include "display/IDisplay.h"

/// Owns the apps, renders the active one and switches between them: the clock, which is part of the firmware
/// and always works, and the installed ones, which are WebAssembly programs in packages (see sdk/).
///
/// Installed apps are loaded when first shown or set up. The ones shown before stay in memory while there is
/// enough, so that they come back with the data they had. One that fails is started again twice, then shows
/// an error on the panel; one that was just updated goes back to its previous version instead. Without enough
/// memory it's tried again every few seconds, which isn't the app's fault.
///
/// They can also take turns on the panel: see setRotation().
///
/// Two files keep the state. Settings, the active app and the rotation are in the settings file, with the repository each
/// app's settings are for: an app from another one doesn't get them. They stay there when an app is removed
/// unless asked otherwise. The registry says which package files are installed. An install, update or removal
/// happens at the moment the registry is saved, so a power cut leaves the old state or the new.
///
/// render() is for the loop task; the other public methods are safe to call from any task.
class AppManager {
public:
    AppManager(const char* settingsFile, const char* registryFile);

    /// Registers an app of the firmware. Call before begin(). The app must outlive the manager. The first
    /// one stands in when an installed app can't run.
    void add(App& app);

    /// Restores the installed apps and their settings, and activates the saved app (or the first one).
    /// Installs the factory apps if they never were.
    void begin();

    /// Installed apps don't run before this: a crash while new firmware is on probation would undo the update.
    /// The first app is shown meanwhile. Stays allowed once it was.
    void allowInstalledApps() { _allowed = true; }

    /// Draws a full frame of the active app and presents it.
    void render(IDisplay& display, uint32_t nowMs);
    /// Lets the active app start what's due and passes on what came in. Part of render(). Returns true if
    /// anything came in.
    bool step(uint32_t nowMs);

    enum class Result : uint8_t {
        Ok,
        UnknownApp,
        NotSaved,
        /// The app doesn't run, problem() tells why
        Failed,
        /// Installed apps aren't allowed to run yet
        NotYet,
    };

    /// Switches to the app with this id and saves the choice. It stays on the panel: this ends the rotation.
    /// Also starts an app that has failed again.
    Result activate(std::string_view id);

    /// Applies and saves settings for the app with this id, then writes the resulting
    /// settings into result. An app that has stopped is started again with them, as they may be why.
    /// source, if given, is the repository of the app that the settings are for: nothing is changed if
    /// another app has taken its place.
    Result setConfig(std::string_view id, JsonObjectConst config, JsonObject result, const char* source = nullptr);

    /// Lets apps take turns on the panel: {enabled, apps: [{id, seconds}]}, in this order. Either may be left
    /// out to keep it as it is. Corrected rather than refused, like an app's settings: unknown apps are left
    /// out, and it takes two to rotate. Writes what applies now into result.
    ///
    /// Apps that have stopped are skipped. Whose turn it is isn't saved, which would wear out the flash.
    Result setRotation(JsonObjectConst changes, JsonObject result);

    /// Installs a package, or replaces the installed one. source is the repository it's from
    /// ("owner/name"), empty for a file. Returns nullptr, or why it wasn't installed. The settings of an app
    /// with the same id from another source aren't passed on.
    const char* install(const uint8_t* data, size_t size, const std::string& source);
    /// Goes back to the version before the last update, with the settings from then.
    const char* rollBack(std::string_view id);
    const char* remove(std::string_view id, bool withSettings);

    /// The repositories that the user added, besides the official one.
    std::vector<std::string> repositories();
    /// Returns nullptr, or why it wasn't changed. Removing one keeps the apps from it.
    const char* addRepository(const std::string& name);
    const char* removeRepository(const std::string& name);

    /// Writes {active, rotation, apps: [{id, name, schema, config, ...}]} for the web UI.
    void describe(JsonObject out);
    /// Empty before begin().
    std::string activeId();
    /// Writes {active, rotating}: what changes by itself during a rotation, to be asked for often.
    void describeActive(JsonObject out);
    /// Makes an app fetch its data again.
    void refresh(std::string_view id);

private:
    struct Previous {
        std::string file;
        std::string version;
        JsonDocument config;
    };
    struct Entry {
        /// Its documents go into PSRAM
        Entry();

        /// One of the firmware's apps, or nullptr for an installed one. The rest is for those
        App* builtIn = nullptr;

        AppManifest manifest;
        /// Its package, empty for a factory app that couldn't be saved
        std::string file;
        std::string source;
        std::unique_ptr<Previous> previous;
        /// Updated, and hasn't run for long enough yet to be sure about it
        bool onTrial = false;
        /// Times in a row that it took the board down
        int crashes = 0;
        /// Why it isn't running any more, empty if it may
        std::string problem;
        /// Its package can't be used, so nothing but removing or replacing it helps
        bool broken = false;

        /// The settings as last applied
        JsonDocument config;
        std::unique_ptr<WasmApp> program;
        /// Stands for the running program, for answers to its requests
        uint32_t token = 0;
        uint32_t shownMs = 0;
        int failures = 0;
        /// Time that it was on the panel and drew it, since it last failed
        uint32_t ranMs = 0;
        uint32_t lastFrameMs = 0;
        /// There wasn't enough memory for it. Tried again at retryMs
        bool waiting = false;
        uint32_t retryMs = 0;

        [[nodiscard]] const char* id() const { return builtIn ? builtIn->id() : manifest.id.c_str(); }
        [[nodiscard]] const char* name() const { return builtIn ? builtIn->name() : manifest.name.c_str(); }
    };

    /// An app's place in the rotation
    struct Turn {
        std::string id;
        uint32_t seconds;
    };

    [[nodiscard]] Entry* find(std::string_view id) const;
    /// The entry to draw: the active one, or the first if that can't run yet
    [[nodiscard]] Entry* shown() const;

    // Call these with _mutex held
    void switchTo(Entry* entry);
    /// Switches to the next app of the rotation when the active one's turn is over
    void rotate(uint32_t nowMs);
    void applyRotation(JsonObjectConst changes);
    void writeRotation(JsonObject out) const;
    bool start(Entry& entry);
    void stop(Entry& entry);
    void failed(Entry& entry, const std::string& reason);
    void makeRoom(const Entry& keep);
    void show(Entry& entry);
    bool configure(Entry& entry, JsonObjectConst changes);
    /// After every frame it drew: once that went well for long enough, the app is trusted
    void proveItself(Entry& entry, uint32_t nowMs);
    /// The saved settings of an app from this source, null if there are none
    [[nodiscard]] JsonObjectConst settingsOf(const std::string& id, const std::string& source) const;
    void setSettings(const std::string& id, const std::string& source, JsonObjectConst config);
    void drawProblem(IDisplay& display, const Entry& entry) const;
    /// Everything that's saved, as it is now
    void snapshotSettings(JsonDocument& doc) const;
    void snapshotRegistry(JsonDocument& doc) const;

    // Call these with _changing held, but not _mutex
    [[nodiscard]] bool saveSettings();
    [[nodiscard]] bool saveRegistry();
    /// Swaps the entry with this id for another one, or removes it. Gives the old one back
    std::unique_ptr<Entry> exchange(std::string_view id, std::unique_ptr<Entry> next, const JsonDocument* settings);
    void loadRegistry();
    /// Rebuilds the list from the packages themselves, for when the registry can't be read
    void recoverRegistry();
    /// Returns false if the registry should have been saved for it and couldn't be
    bool installFactoryApps();
    void deleteUnusedPackages();
    /// Does what render() can't, as it writes to the flash
    void settleTrials();

    const char* _settingsFile;
    const char* _registryFile;
    std::vector<std::unique_ptr<Entry>> _entries;
    Entry* _active = nullptr;
    AppNetwork _network;
    std::atomic<bool> _allowed{false};
    bool _showing = false;  // whether the active app was told that it's shown
    std::vector<Turn> _rotation;
    bool _rotating = false;
    // When the active app's turn began: with its first frame, so loading it doesn't count
    bool _turnStarted = false;
    uint32_t _turnStartedMs = 0;
    uint32_t _lastToken = 0;
    uint32_t _lastFile = 0;
    // Set by the loop task when there is something for settleTrials()
    std::string _toRollBack;
    bool _registryChanged = false;

    // Saved settings of every app there ever was, unless they were removed with it
    JsonDocument _settings;
    // Which repository they are for, by id
    JsonDocument _sources;
    std::vector<std::string> _factoryInstalled;
    std::vector<std::string> _repositories;

    // Held by a change until it's saved, so that changes are saved in order. Always taken before _mutex,
    // which isn't held while the flash is written: render() needs it for every frame
    std::mutex _changing;
    std::mutex _mutex;
};

#endif
