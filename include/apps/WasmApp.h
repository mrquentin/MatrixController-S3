#pragma once

#ifndef _WASMAPP_h
#define _WASMAPP_h

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <ArduinoJson.h>
#include "apps/AppPackage.h"
#include "display/IDisplay.h"

/// An installed app that is loaded: a WebAssembly program (see sdk/) with its own memory, run by WAMR.
///
/// The app can only call what WasmApp.cpp offers it, and can't read or write anything but its own memory.
/// A call that takes too long, or does something invalid, stops the app: from then on every call returns
/// false and problem() tells why. The controller carries on.
///
/// Not thread-safe, across all apps: the runtime is shared, so only one call at a time.
class WasmApp {
public:
    /// Sends a web request for the app, see AppNetwork::ask()
    using Ask = std::function<int32_t(const char* request, size_t length)>;

    /// Loads an app. Returns nullptr and sets problem if that's not possible. code is copied. id is for the
    /// log and CrashGuard. outOfMemory tells whether it may work later.
    static std::unique_ptr<WasmApp> load(const char* id, const AppPackage::Code& code, Ask ask, std::string& problem,
                                         bool& outOfMemory);
    ~WasmApp();
    WasmApp(const WasmApp&) = delete;
    WasmApp& operator=(const WasmApp&) = delete;

    /// Changes the settings given, and sets applied to all of them as they are now.
    bool configure(JsonObjectConst settings, JsonDocument& applied);
    bool activate() { return call(Export::Activate); }
    bool deactivate() { return call(Export::Deactivate); }
    /// Starts whatever is due, such as fetching new data. Call before every frame.
    bool step(uint32_t nowMs) { return call(Export::Step, nowMs); }
    bool refresh() { return call(Export::Refresh); }
    /// Draws one frame. The display has to be cleared before and presented after.
    bool render(IDisplay& display, uint32_t nowMs);
    /// Hands over the answer to a request. content is nullptr unless status is 200.
    bool answer(int32_t request, int status, const JsonDocument* content);

    [[nodiscard]] const std::string& problem() const { return _problem; }

private:
    enum Export : uint8_t { Input, Configure, Activate, Deactivate, Step, Refresh, HttpDone, Render, ExportCount };
    friend struct WasmHost;

    WasmApp() = default;
    bool start(const AppPackage::Code& code);
    bool call(Export function, uint32_t first = 0, uint32_t second = 0, uint32_t* result = nullptr);
    bool call(void* function, int instructions, uint32_t* arguments, uint32_t count);
    /// Copies data into the app, for the call that follows
    bool pass(const char* data, size_t size);

    std::string _id;
    Ask _ask;
    std::string _problem;
    /// What the last call handed over
    std::string _result;
    /// A value in the answer that the app is reading. Its number in the app is its place in _values, from 1
    struct Value {
        JsonVariantConst value;
        // Where it was found, for the next one
        JsonArrayConst::iterator inArray, arrayEnd;
        JsonObjectConst::iterator inObject, objectEnd;
        const char* key = nullptr;
    };
    std::vector<Value> _values;
    /// Only while rendering
    IDisplay* _display = nullptr;
    uint32_t _calledMs = 0;

    // WAMR's handles, and the program, which it uses for as long as it's loaded
    void* _code = nullptr;
    void* _module = nullptr;
    void* _instance = nullptr;
    void* _environment = nullptr;
    void* _exports[ExportCount] = {};
};

#endif
