#pragma once

#ifndef _NVS_h
#define _NVS_h

#include <cstdint>
#include <string>

/// Strings in NVS (flash key-value storage). Unlike files on LittleFS, NVS survives
/// "pio run -t uploadfs" and firmware updates.
namespace Nvs {
    enum class Lookup : uint8_t {
        Present,
        Absent,
        /// NVS couldn't be read, so there's no telling
        Unknown,
    };

    /// Whether the key was written, for when a failure to read it matters.
    [[nodiscard]] Lookup find(const char* space, const char* key);
    /// Empty when the key was never written, or can't be read.
    std::string read(const char* space, const char* key);
    /// Returns false, with the reason logged, if the value couldn't be saved.
    bool write(const char* space, const char* key, const std::string& value);
    /// Returns false, with the reason logged, if the key may still be there. One that was never written is fine.
    bool remove(const char* space, const char* key);
}

#endif
