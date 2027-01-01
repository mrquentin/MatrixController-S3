#pragma once

#ifndef _APPPACKAGE_h
#define _APPPACKAGE_h

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <ArduinoJson.h>

/// What an app may reach on the network.
struct AppPermissions {
    /// Exact names of https hosts
    std::vector<std::string> hosts;
    /// The text setting that names a host on the local network, which may then be reached over plain http.
    /// Empty if there's none
    std::string lan;

    bool operator==(const AppPermissions& other) const { return hosts == other.hosts && lan == other.lan; }
    void read(JsonObjectConst from);
    void write(JsonObject to) const;

    /// Whether the app may send a request to url. lanHost is what the lan setting is set to.
    [[nodiscard]] bool allows(std::string_view url, std::string_view lanHost) const;
};

/// What a package says about its app (manifest.json, written by sdk/build.py).
struct AppManifest {
    std::string id;
    std::string name;
    std::string version;
    std::string api;
    std::string description;
    std::string icon;
    std::string tint;
    AppPermissions permissions;
    /// {"schema": the settings as form fields, "config": their defaults}
    JsonDocument settings;
};

/// Reads app packages: uncompressed tar archives of manifest.json and app.wasm, in this order. Everything in
/// one comes from someone else, so it's all checked. No Arduino dependencies, so it's unit tested.
namespace AppPackage {
    constexpr size_t MaxSize = 256 * 1024;
    /// How much of a package's start is enough for readManifest()
    constexpr size_t MaxManifestSize = 16 * 1024;
    /// What the firmware offers to apps, as in sdk/include/matrix/MatrixApp.h
    constexpr int ApiMajor = 1;
    constexpr int ApiMinor = 0;

    /// What read() and readManifest() return when the package may be fine
    extern const char* const NotEnoughMemory;

    struct Code {
        const uint8_t* data = nullptr;
        size_t size = 0;
    };

    /// These return nullptr, or what's wrong with the package, for the web UI.
    /// data may be cut off after the manifest.
    const char* readManifest(const uint8_t* data, size_t size, AppManifest& manifest);
    const char* read(const uint8_t* data, size_t size, AppManifest& manifest, Code& code);

    /// Memory an app may start with and grow to, in WebAssembly's 64 KB pages
    constexpr uint32_t MaxMemoryPages = 8;
    /// Checks what the WebAssembly runtime doesn't: that nothing in the program runs by itself while it's
    /// loaded, before its limits apply, and that it doesn't start with too much memory. Part of read().
    const char* checkProgram(const Code& code);

    /// The host in what was typed or pasted: "192.168.1.20" from "http://192.168.1.20:10101/".
    std::string hostName(std::string_view text);

    /// True if this firmware runs apps made for this API version, e.g. "1.0".
    bool supportsApi(std::string_view version);
    /// 1 to 32 of a-z, 0-9 and -: ids are used in file names and saved settings
    bool isValidId(std::string_view id);
    /// Three numbers, e.g. "1.2.3"
    bool isValidVersion(std::string_view version);
    /// "owner/name" from that or a github.com address, empty if it's neither.
    std::string repositoryName(std::string_view text);
}

#endif
