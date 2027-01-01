#pragma once

#ifndef _CATALOGINDEX_h
#define _CATALOGINDEX_h

#include <cstddef>
#include <string>
#include <string_view>
#include <ArduinoJson.h>
#include "apps/AppPackage.h"

/// Reads a repository's index.json, the list of its apps that sdk/catalog.py writes:
/// {"apps": [{"id", "name", "description", "icon", "tint", "versions": [{"version", "api", "path", "size",
/// "sha256", "permissions"}]}]}. No Arduino dependencies, so it's unit tested.
namespace CatalogIndex {
    /// A version that can be installed
    struct Download {
        std::string path;
        size_t size = 0;
        std::string sha256;
        AppPermissions permissions;
    };

    /// Keeps only the fields above
    void buildFilter(JsonDocument& filter);
    /// Writes the apps for the web UI: [{id, name, description, icon, tint, version, size, sha256, permissions}],
    /// each with the newest version that this firmware runs, or version null if there's none.
    void describe(JsonObjectConst index, JsonArray out);
    /// Finds a version of an app. Returns false if it isn't there or its entry can't be used.
    bool find(JsonObjectConst index, std::string_view id, std::string_view version, Download& download);
    /// Only below the index, and nothing that a server could understand another way.
    bool isSafePath(std::string_view path);
}

#endif
