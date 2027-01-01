#pragma once

#ifndef _APPCATALOG_h
#define _APPCATALOG_h

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <ArduinoJson.h>
#include "apps/AppManager.h"
#include "apps/PsramJson.h"

/// The apps that can be installed from GitHub: the official repository's (APPS_GITHUB_REPO, a build flag in
/// platformio.ini) and those the user added. A repository offers apps with an index.json in its catalog
/// branch (see CatalogIndex.h), with the packages next to it.
///
/// Looking them up and installing run on a task of their own (TLS requests take seconds) and report through
/// describe(). Nothing is looked up until asked for.
class AppCatalog {
public:
    explicit AppCatalog(AppManager& apps) : _apps(apps) {}

    /// Starts reading every repository's list. Returns false if something is underway.
    bool refresh();
    /// Starts installing this version of an app. Returns false if something is underway. The list has to
    /// have been read, and the package has to need the permissions given there. sha256 and
    /// permissions are as listed when the user agreed: the list may have been read again since.
    bool install(const std::string& repository, const std::string& id, const std::string& version, const std::string& sha256,
                 const AppPermissions& permissions);

    [[nodiscard]] static const char* official();
    /// Writes {busy, installing, error, repositories: [{name, official, error, checkedSecondsAgo, apps}]}.
    void describe(JsonObject out);

private:
    struct Repository {
        std::string name;
        /// nullptr until it was read
        std::unique_ptr<LimitedJson> index;
        std::string error;
        uint32_t checkedAtMs = 0;
    };

    bool start();
    static void entry(void* self);
    void run();
    void readIndex(const std::string& name);
    /// Returns why it wasn't installed, empty if it was
    std::string download(const std::string& repository, const std::string& id, const std::string& version, const std::string& sha256, const AppPermissions& permissions);

    AppManager& _apps;

    // Guards the rest
    std::mutex _mutex;
    bool _busy = false;
    std::vector<Repository> _repositories;
    // What to install, empty to read the lists
    std::string _repository;
    std::string _id;
    std::string _version;
    std::string _sha256;
    AppPermissions _permissions;
    /// Why the last install failed
    std::string _error;
};

#endif
