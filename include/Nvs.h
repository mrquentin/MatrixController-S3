#pragma once

#ifndef _NVS_h
#define _NVS_h

#include <string>

/// Strings in NVS (flash key-value storage). Unlike files on LittleFS, NVS survives
/// "pio run -t uploadfs" and firmware updates.
namespace Nvs {
    /// Empty when the key was never written.
    std::string read(const char* space, const char* key);
    /// Returns false, with the reason logged, if the value couldn't be saved.
    bool write(const char* space, const char* key, const std::string& value);
    /// Returns false if the key is still there. One that was never written is fine.
    bool remove(const char* space, const char* key);
}

#endif
