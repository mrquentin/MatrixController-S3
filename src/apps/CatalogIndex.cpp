#include "apps/CatalogIndex.h"

#include <algorithm>
#include <cctype>
#include "ota/Version.h"

namespace {
    constexpr size_t MaxApps = 64;

    /// The newest version that this firmware runs, null if there's none.
    JsonObjectConst newest(const JsonObjectConst app) {
        JsonObjectConst found;
        for (const JsonObjectConst version : app["versions"].as<JsonArrayConst>()) {
            const char* number = version["version"] | "";
            if (!AppPackage::supportsApi(version["api"] | "") || !AppPackage::isValidVersion(number)) continue;
            if (found.isNull() || Version::isNewer(number, found["version"] | "")) found = version;
        }
        return found;
    }
}

namespace CatalogIndex {
    void buildFilter(JsonDocument& filter) {
        const JsonObject app = filter["apps"][0].to<JsonObject>();
        for (const char* key : {"id", "name", "description", "icon", "tint"}) app[key] = true;
        const JsonObject version = app["versions"][0].to<JsonObject>();
        for (const char* key : {"version", "api", "path", "size", "sha256", "permissions"}) version[key] = true;
    }

    void describe(const JsonObjectConst index, JsonArray out) {
        for (const JsonObjectConst app : index["apps"].as<JsonArrayConst>()) {
            if (out.size() >= MaxApps) return;
            const char* id = app["id"] | "";
            if (!AppPackage::isValidId(id)) continue;
            JsonObject entry = out.add<JsonObject>();
            entry["id"] = app["id"];
            entry["name"] = app["name"] | id;
            entry["description"] = app["description"] | "";
            entry["icon"] = app["icon"] | "";
            entry["tint"] = app["tint"] | "";
            const JsonObjectConst version = newest(app);
            entry["version"] = version["version"];
            if (version.isNull()) continue;
            entry["size"] = version["size"] | 0;
            entry["sha256"] = version["sha256"];
            AppPermissions permissions;
            permissions.read(version["permissions"]);
            permissions.write(entry["permissions"].to<JsonObject>());
        }
    }

    bool find(const JsonObjectConst index, const std::string_view id, const std::string_view version, Download& download) {
        for (const JsonObjectConst app : index["apps"].as<JsonArrayConst>()) {
            if (id != (app["id"] | "")) continue;
            for (const JsonObjectConst entry : app["versions"].as<JsonArrayConst>()) {
                if (version != (entry["version"] | "")) continue;
                download.path = entry["path"] | "";
                download.size = entry["size"] | 0;
                download.sha256 = entry["sha256"] | "";
                download.permissions.read(entry["permissions"]);
                return isSafePath(download.path) && download.size > 0 && download.size <= AppPackage::MaxSize && download.sha256.size() == 64;
            }
        }
        return false;
    }

    bool isSafePath(const std::string_view path) {
        return !path.empty() && path.size() <= 128 && path.front() != '/' && path.find("..") == std::string_view::npos &&
               std::all_of(path.begin(), path.end(), [](const unsigned char c) {
                   return isalnum(c) || c == '-' || c == '_' || c == '.' || c == '/';
               });
    }
}
