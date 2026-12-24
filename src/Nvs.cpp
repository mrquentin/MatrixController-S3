#include "Nvs.h"

#include <Preferences.h>
// Brings in nvs.h, which by its own name would be this Nvs.h where file names ignore case
#include <nvs_flash.h>
#include "Log.h"

namespace {
    /// Makes a change and commits it. Returns false, with the reason logged, if either failed.
    template <typename Change>
    bool edit(const char* space, const char* key, const char* what, Change change) {
        nvs_handle_t handle;
        esp_err_t error = nvs_open(space, NVS_READWRITE, &handle);
        if (error == ESP_OK) {
            error = change(handle);
            if (error == ESP_OK) error = nvs_commit(handle);
            nvs_close(handle);
        }
        if (error != ESP_OK) LOGF("NVS: failed to %s %s/%s: %s\n", what, space, key, esp_err_to_name(error));
        return error == ESP_OK;
    }
}

namespace Nvs {
    Lookup find(const char* space, const char* key) {
        nvs_handle_t handle;
        // Read-only, a namespace that was never written to isn't found either
        esp_err_t error = nvs_open(space, NVS_READONLY, &handle);
        if (error == ESP_OK) {
            size_t length = 0;
            error = nvs_get_str(handle, key, nullptr, &length);
            nvs_close(handle);
        }
        if (error == ESP_OK) return Lookup::Present;
        if (error == ESP_ERR_NVS_NOT_FOUND) return Lookup::Absent;
        LOGF("NVS: failed to read %s/%s: %s\n", space, key, esp_err_to_name(error));
        return Lookup::Unknown;
    }

    std::string read(const char* space, const char* key) {
        Preferences prefs;
        // Opened read-write so a missing namespace is created instead of logged as an error;
        // isKey() avoids the library's error log for keys that were never saved
        prefs.begin(space, false);
        std::string value = prefs.isKey(key) ? prefs.getString(key).c_str() : "";
        prefs.end();
        return value;
    }

    bool write(const char* space, const char* key, const std::string& value) {
        // Not Preferences::putString(): it returns the length written, so 0 both when saving an
        // empty string (the password of an open network) and when saving failed
        return edit(space, key, "save", [&](const nvs_handle_t handle) {
            return nvs_set_str(handle, key, value.c_str());
        });
    }

    bool remove(const char* space, const char* key) {
        // Not Preferences::isKey() and remove(): a key that can't be read looks absent to them
        return edit(space, key, "remove", [&](const nvs_handle_t handle) {
            const esp_err_t error = nvs_erase_key(handle, key);
            return error == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : error;
        });
    }
}
