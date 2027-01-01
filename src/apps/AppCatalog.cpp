#include "apps/AppCatalog.h"

#include <algorithm>
#include <cstring>
#include <new>
#include <mbedtls/sha256.h>
#include "Log.h"
#include "apps/CatalogIndex.h"
#include "apps/PsramJson.h"
#include "net/HttpJson.h"
#include "ota/FirmwareUpdate.h"

#ifndef APPS_GITHUB_REPO
#define APPS_GITHUB_REPO ""
#endif

namespace {
    constexpr uint16_t TimeoutMs = 15000;
    // TLS needs about 8 KB of stack
    constexpr uint32_t StackSize = 12288;
    /// How much memory a repository's list may take
    constexpr size_t MaxIndex = 192 * 1024;

    // Not GitHub's API, which only answers 60 requests an hour
    String addressOf(const std::string& repository, const std::string& path) {
        return String("https://raw.githubusercontent.com/") + repository.c_str() + "/catalog/" + path.c_str();
    }

    HttpOptions gitHubOptions() {
        static const String userAgent = String("MatrixController/") + FirmwareUpdate::version();
        HttpOptions options;
        options.timeoutMs = TimeoutMs;
        // Like firmware, apps must come from GitHub and nobody in between
        options.verifyCertificate = true;
        options.userAgent = userAgent.c_str();
        return options;
    }

    std::string failure(const int status) {
        if (status == HTTP_CODE_NOT_FOUND) return "This repository doesn't offer apps";
        if (status == HttpInvalidJson) return "Its list of apps can't be read";
        if (status < 0) return HTTPClient::errorToString(status).c_str();
        return "GitHub answered " + std::to_string(status);
    }

    std::string digestOf(const uint8_t* data, const size_t size) {
        uint8_t digest[32];
        if (mbedtls_sha256_ret(data, size, digest, 0) != 0) return {};
        char text[65];
        for (size_t i = 0; i < sizeof(digest); ++i) snprintf(text + 2 * i, 3, "%02x", digest[i]);
        return text;
    }
}

const char* AppCatalog::official() {
    return APPS_GITHUB_REPO;
}

bool AppCatalog::refresh() {
    {
        std::lock_guard lock(_mutex);
        if (_busy) return false;
        _busy = true;
        _id.clear();
    }
    return start();
}

bool AppCatalog::install(const std::string& repository, const std::string& id, const std::string& version,
                          const std::string& sha256, const AppPermissions& permissions) {
    {
        std::lock_guard lock(_mutex);
        if (_busy) return false;
        _busy = true;
        _repository = repository;
        _id = id;
        _version = version;
        _sha256 = sha256;
        _permissions = permissions;
        _error.clear();
    }
    return start();
}

bool AppCatalog::start() {
    if (xTaskCreate(entry, "catalog", StackSize, this, 1, nullptr) == pdPASS) return true;
    std::lock_guard lock(_mutex);
    _busy = false;
    _error = "Not enough memory";
    return true;  // describe() tells
}

void AppCatalog::entry(void* self) {
    static_cast<AppCatalog*>(self)->run();
    vTaskDelete(nullptr);
}

void AppCatalog::run() {
    std::string repository, id, version, sha256;
    AppPermissions permissions;
    {
        std::lock_guard lock(_mutex);
        repository = _repository;
        id = _id;
        version = _version;
        sha256 = _sha256;
        permissions = _permissions;
    }

    std::string error;
    if (!id.empty()) {
        try {
            error = download(repository, id, version, sha256, permissions);
        } catch (const std::bad_alloc&) {
            error = "Not enough memory";
        }
        if (!error.empty()) LOGF("Apps: %s wasn't installed: %s\n", id.c_str(), error.c_str());
    } else {
        std::vector<std::string> names = _apps.repositories();
        if (official()[0] != '\0') names.insert(names.begin(), official());
        {
            // In the same order, without those that were removed
            std::lock_guard lock(_mutex);
            std::vector<Repository> next(names.size());
            for (size_t i = 0; i < names.size(); ++i) {
                next[i].name = names[i];
                for (Repository& known : _repositories) {
                    if (known.name == names[i]) next[i] = std::move(known);
                }
            }
            _repositories = std::move(next);
        }
        for (const std::string& name : names) {
            try {
                readIndex(name);
            } catch (const std::bad_alloc&) {
                LOGF("Apps: not enough memory for the list of %s\n", name.c_str());
            }
        }
    }

    std::lock_guard lock(_mutex);
    if (!id.empty()) _error = error;
    _id.clear();
    _busy = false;
}

void AppCatalog::readIndex(const std::string& name) {
    JsonDocument filter;
    CatalogIndex::buildFilter(filter);
    auto index = std::make_unique<LimitedJson>(MaxIndex);
    int status = fetchJson(addressOf(name, "index.json"), index->doc, &filter, gitHubOptions());
    if (status == HTTP_CODE_OK && !index->doc["apps"].is<JsonArrayConst>()) status = HttpInvalidJson;

    std::lock_guard lock(_mutex);
    const auto repository = std::find_if(_repositories.begin(), _repositories.end(), [&name](const Repository& r) { return r.name == name; });
    if (repository == _repositories.end()) return;
    if (status != HTTP_CODE_OK) {
        // The list from before is still shown, with its age
        repository->error = failure(status);
        return;
    }
    repository->index = std::move(index);
    repository->error.clear();
    repository->checkedAtMs = millis();
}

std::string AppCatalog::download(const std::string& repository, const std::string& id, const std::string& version,
                          const std::string& sha256, const AppPermissions& permissions) {
    CatalogIndex::Download wanted;
    {
        std::lock_guard lock(_mutex);
        const auto known = std::find_if(_repositories.begin(), _repositories.end(), [&repository](const Repository& r) { return r.name == repository; });
        if (known == _repositories.end() || !known->index || !CatalogIndex::find(known->index->doc.as<JsonObjectConst>(), id, version, wanted)) {
            return "This version isn't in the repository's list any more";
        }
        if (wanted.sha256 != sha256 || !(wanted.permissions == permissions)) return "The repository has changed this version. Look at it again before you install it";
    }

    HttpRequest request;
    const int status = request.send(addressOf(repository, wanted.path), gitHubOptions());
    if (status != HTTP_CODE_OK) return status == HTTP_CODE_NOT_FOUND ? "The package is missing from the repository" : failure(status);
    if (request.size() >= 0 && static_cast<size_t>(request.size()) != wanted.size) return "The package isn't the one in the list";

    const std::unique_ptr<uint8_t, decltype(&free)> package(
        static_cast<uint8_t*>(heap_caps_malloc(wanted.size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)), &free);
    if (!package) return "Not enough memory";
    WiFiClient& stream = request.body();
    size_t received = 0;
    uint32_t lastDataMs = millis();
    while (received < wanted.size) {
        const int waiting = stream.available();
        if (waiting <= 0) {
            if (!stream.connected() || millis() - lastDataMs > TimeoutMs) return "Download interrupted";
            delay(5);
            continue;
        }
        const int read = stream.read(package.get() + received, std::min(static_cast<size_t>(waiting), wanted.size - received));
        if (read <= 0) continue;
        lastDataMs = millis();
        received += read;
    }

    if (digestOf(package.get(), wanted.size) != wanted.sha256) return "The package was damaged on the way, try again";
    AppManifest manifest;
    AppPackage::Code code;
    if (const char* problem = AppPackage::read(package.get(), wanted.size, manifest, code)) return problem;
    // What the user agreed to is what's in the list
    if (manifest.id != id || manifest.version != version || !(manifest.permissions == wanted.permissions)) {
        return "The package isn't the one in the list";
    }
    const char* problem = _apps.install(package.get(), wanted.size, repository);
    return problem ? problem : "";
}

void AppCatalog::describe(JsonObject out) {
    // Those that were just added aren't read yet
    std::vector<std::string> names = _apps.repositories();
    if (official()[0] != '\0') names.insert(names.begin(), official());

    std::lock_guard lock(_mutex);
    out["busy"] = _busy;
    if (_busy && !_id.empty()) out["installing"] = _id;
    if (!_error.empty()) out["error"] = _error;
    JsonArray list = out["repositories"].to<JsonArray>();
    for (const std::string& name : names) {
        JsonObject entry = list.add<JsonObject>();
        entry["name"] = name;
        entry["official"] = name == official();
        const JsonArray apps = entry["apps"].to<JsonArray>();
        const auto known = std::find_if(_repositories.begin(), _repositories.end(), [&name](const Repository& r) { return r.name == name; });
        if (known == _repositories.end()) continue;
        if (!known->error.empty()) entry["error"] = known->error;
        if (!known->index) continue;
        entry["checkedSecondsAgo"] = (millis() - known->checkedAtMs) / 1000;
        CatalogIndex::describe(known->index->doc.as<JsonObjectConst>(), apps);
    }
}
