#include "apps/AppPackage.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

namespace {
    constexpr size_t BlockSize = 512;
    constexpr size_t MaxFields = 32;
    constexpr size_t MaxHosts = 8;

    /// The file whose header is at offset. Moves offset on to the next header. Returns false if it isn't
    /// an ordinary file with this name that lies within the archive, which data may be only the start of.
    bool readEntry(const uint8_t* data, const size_t size, size_t& offset, const char* name, AppPackage::Code& content) {
        if (size < BlockSize || offset > size - BlockSize) return false;
        const auto* header = reinterpret_cast<const char*>(data + offset);
        // Without a folder (prefix) or links, so there's nothing to escape from
        if (strncmp(header, name, 100) != 0 || memcmp(header + 257, "ustar", 5) != 0 || header[345] != '\0') return false;
        if (header[156] != '0' && header[156] != '\0') return false;

        uint32_t sum = 0;
        for (size_t i = 0; i < BlockSize; ++i) sum += i >= 148 && i < 156 ? ' ' : data[offset + i];
        char number[13] = {};
        memcpy(number, header + 148, 8);
        if (strtoul(number, nullptr, 8) != sum) return false;

        memcpy(number, header + 124, 12);
        const size_t length = strtoul(number, nullptr, 8);
        const size_t start = offset + BlockSize;
        if (length > AppPackage::MaxSize || length > size - start) return false;
        content = {data + start, length};
        offset = start + (length + BlockSize - 1) / BlockSize * BlockSize;
        return true;
    }

    bool isLowercaseHost(const std::string_view host) {
        return !host.empty() && std::all_of(host.begin(), host.end(), [](const unsigned char c) {
            return (c >= 'a' && c <= 'z') || isdigit(c) || c == '-' || c == '.';
        });
    }

    /// The web UI builds a form from the fields, and saved settings are read by them.
    bool isValidSchema(const JsonArrayConst schema) {
        if (schema.isNull() || schema.size() > MaxFields) return false;
        for (const JsonObjectConst field : schema) {
            const std::string_view type = field["type"] | "";
            if (!field["key"].is<const char*>() || !field["label"].is<const char*>()) return false;
            if (type == "text") {
                if (!field["maxLength"].is<uint16_t>()) return false;
            } else if (type == "number") {
                if (!field["min"].is<int32_t>() || !field["max"].is<int32_t>()) return false;
            } else if (type == "select") {
                if (field["options"].as<JsonArrayConst>().isNull()) return false;
                for (const JsonObjectConst option : field["options"].as<JsonArrayConst>()) {
                    if (!option["value"].is<const char*>() || !option["label"].is<const char*>()) return false;
                }
            } else if (type != "bool" && type != "color") {
                return false;
            }
        }
        return true;
    }

    struct Url {
        bool https;
        std::string host;
    };

    /// Only what HTTPClient would understand the same way. Anything unusual is refused.
    bool parseUrl(std::string_view url, Url& parts) {
        constexpr std::string_view Https = "https://", Http = "http://";
        parts.https = url.substr(0, Https.size()) == Https;
        if (!parts.https && url.substr(0, Http.size()) != Http) return false;
        url.remove_prefix(parts.https ? Https.size() : Http.size());
        if (std::any_of(url.begin(), url.end(), [](const unsigned char c) { return c <= ' ' || c == 0x7F; })) return false;

        std::string_view host = url.substr(0, url.find_first_of("/?#\\"));
        if (host.find('@') != std::string_view::npos || (host.size() < url.size() && url[host.size()] != '/')) return false;
        if (const size_t colon = host.find(':'); colon != std::string_view::npos) {
            const std::string_view port = host.substr(colon + 1);
            if (port.empty() || port.size() > 5 || !std::all_of(port.begin(), port.end(), [](const unsigned char c) { return isdigit(c); })) {
                return false;
            }
            // The permission is for a web service, not for anything else on the same machine
            if (parts.https && port != "443") return false;
            host = host.substr(0, colon);
        }
        parts.host.assign(host);
        std::transform(parts.host.begin(), parts.host.end(), parts.host.begin(), [](const unsigned char c) { return tolower(c); });
        return !parts.host.empty();
    }
}

void AppPermissions::read(const JsonObjectConst from) {
    hosts.clear();
    for (const JsonVariantConst host : from["hosts"].as<JsonArrayConst>()) hosts.emplace_back(host | "");
    lan = from["lan"] | "";
}

void AppPermissions::write(JsonObject to) const {
    JsonArray list = to["hosts"].to<JsonArray>();
    for (const std::string& host : hosts) list.add(host);
    to["lan"] = lan;
}

bool AppPermissions::allows(const std::string_view url, const std::string_view lanHost) const {
    Url parts;
    if (!parseUrl(url, parts)) return false;
    if (parts.https) return std::find(hosts.begin(), hosts.end(), parts.host) != hosts.end();
    if (lan.empty() || lanHost.size() != parts.host.size()) return false;
    return std::equal(lanHost.begin(), lanHost.end(), parts.host.begin(),
                      [](const unsigned char a, const char b) { return tolower(a) == b; });
}

namespace AppPackage {
    const char* readManifest(const uint8_t* data, const size_t size, AppManifest& manifest) {
        size_t offset = 0;
        Code text;
        if (!readEntry(data, size, offset, "manifest.json", text) || text.size > MaxManifestSize - BlockSize) {
            return "Not an app package";
        }
        JsonDocument doc;
        if (deserializeJson(doc, text.data, text.size)) return "The package's manifest can't be read";

        manifest.id = doc["id"] | "";
        manifest.name = doc["name"] | "";
        manifest.version = doc["version"] | "";
        manifest.api = doc["api"] | "";
        manifest.description = doc["description"] | "";
        manifest.icon = doc["icon"] | "";
        manifest.tint = doc["tint"] | "";
        manifest.permissions.read(doc["permissions"]);
        manifest.settings.clear();
        manifest.settings["schema"] = doc["schema"];
        manifest.settings["config"] = doc["config"];

        if (!isValidId(manifest.id) || !isValidVersion(manifest.version) || manifest.name.empty() || manifest.name.size() > 32) {
            return "The package's manifest is incomplete";
        }
        if (!supportsApi(manifest.api)) return "The app needs newer firmware, or was made for older firmware";
        if (!isValidSchema(doc["schema"]) || doc["config"].as<JsonObjectConst>().isNull()) {
            return "The package's settings are invalid";
        }
        const AppPermissions& permissions = manifest.permissions;
        if (permissions.hosts.size() > MaxHosts || !std::all_of(permissions.hosts.begin(), permissions.hosts.end(), isLowercaseHost)) {
            return "The package's permissions are invalid";
        }
        if (!permissions.lan.empty()) {
            bool found = false;
            for (const JsonObjectConst field : doc["schema"].as<JsonArrayConst>()) {
                found |= permissions.lan == (field["key"] | "") && std::string_view(field["type"] | "") == "text";
            }
            // The host has to be typed in by the user, so the app can't come with one
            if (!found || std::string_view(doc["config"][permissions.lan] | "?") != "") {
                return "The package's permissions are invalid";
            }
        }
        return manifest.settings.overflowed() ? "Not enough memory" : nullptr;
    }

    const char* read(const uint8_t* data, const size_t size, AppManifest& manifest, Code& code) {
        if (size > MaxSize) return "The package is too large";
        if (const char* problem = readManifest(data, size, manifest)) return problem;
        size_t offset = 0;
        Code text;
        if (!readEntry(data, size, offset, "manifest.json", text) || !readEntry(data, size, offset, "app.wasm", code)) {
            return "The package is incomplete";
        }
        // Then only the empty blocks at the end
        if (offset > size || !std::all_of(data + offset, data + size, [](const uint8_t byte) { return byte == 0; })) {
            return "The package has unknown contents";
        }
        return nullptr;
    }

    bool supportsApi(const std::string_view version) {
        const std::string text(version);
        char* end = nullptr;
        const long major = strtol(text.c_str(), &end, 10);
        if (end == text.c_str() || *end != '.') return false;
        const char* minorText = end + 1;
        const long minor = strtol(minorText, &end, 10);
        return end != minorText && *end == '\0' && major == ApiMajor && minor >= 0 && minor <= ApiMinor;
    }

    bool isValidId(const std::string_view id) {
        return !id.empty() && id.size() <= 32 && id.front() != '-' && std::all_of(id.begin(), id.end(), [](const unsigned char c) {
            return (c >= 'a' && c <= 'z') || isdigit(c) || c == '-';
        });
    }

    bool isValidVersion(const std::string_view version) {
        int parts = 0;
        size_t digits = 0;
        for (const char c : version) {
            if (isdigit(static_cast<unsigned char>(c))) {
                if (++digits > 5) return false;
            } else if (c == '.' && digits > 0) {
                ++parts;
                digits = 0;
            } else {
                return false;
            }
        }
        return parts == 2 && digits > 0;
    }

    std::string repositoryName(std::string_view text) {
        while (!text.empty() && isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
        while (!text.empty() && isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
        for (const std::string_view prefix : {"https://", "http://", "www.", "github.com/"}) {
            if (text.substr(0, prefix.size()) == prefix) text.remove_prefix(prefix.size());
        }
        const size_t slash = text.find('/');
        if (slash == std::string_view::npos) return {};
        const std::string_view owner = text.substr(0, slash);
        std::string_view name = text.substr(slash + 1);
        name = name.substr(0, name.find_first_of("/?#"));
        if (name.size() > 4 && name.substr(name.size() - 4) == ".git") name.remove_suffix(4);

        const auto isName = [](const std::string_view part, const bool dots) {
            return !part.empty() && part.size() <= 100 && part != "." && part != ".." && std::all_of(part.begin(), part.end(), [dots](const unsigned char c) {
                return isalnum(c) || c == '-' || (dots && (c == '_' || c == '.'));
            });
        };
        if (!isName(owner, false) || !isName(name, true)) return {};
        return std::string(owner) + "/" + std::string(name);
    }
}
