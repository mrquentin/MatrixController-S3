#include "Nvs.h"

#include <Preferences.h>
// Brings in nvs.h, which by its own name would be this Nvs.h where file names ignore case
#include <nvs_flash.h>
#include "Log.h"

namespace Nvs {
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
        nvs_handle_t handle;
        esp_err_t error = nvs_open(space, NVS_READWRITE, &handle);
        if (error == ESP_OK) {
            error = nvs_set_str(handle, key, value.c_str());
            if (error == ESP_OK) error = nvs_commit(handle);
            nvs_close(handle);
        }
        if (error != ESP_OK) LOGF("NVS: failed to save %s/%s: %s\n", space, key, esp_err_to_name(error));
        return error == ESP_OK;
    }

    bool remove(const char* space, const char* key) {
        Preferences prefs;
        const bool removed = prefs.begin(space, false) && (!prefs.isKey(key) || prefs.remove(key));
        prefs.end();
        if (!removed) LOGF("NVS: failed to remove %s/%s\n", space, key);
        return removed;
    }
}
