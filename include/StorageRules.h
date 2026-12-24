#pragma once

#ifndef _STORAGERULES_h
#define _STORAGERULES_h

#include <string>
#include <ArduinoJson.h>
#include "Nvs.h"
#include "Storage.h"

/// What Storage decides, apart from the flash and files it decides about so it can be tested.
namespace StorageRules {
    enum class BootAction : uint8_t {
        Use,
        /// There has never been a file system here
        Format,
        /// There is or was one, whose files may be recoverable
        ReportDamaged,
        ReportUnavailable,
    };

    /// What to do at boot. readable tells whether the flash could be read, superblock whether a LittleFS
    /// was recognized in it, and usedBefore whether NVS says this board has had a working one. That last
    /// one matters because a files upload erases both superblocks first: cut off right there, the flash
    /// looks as if there had never been any files. When NVS can't tell, assume there were.
    inline BootAction atBoot(const bool mounted, const bool readable, const bool superblock, const Nvs::Lookup usedBefore) {
        if (mounted) return BootAction::Use;
        if (!readable) return BootAction::ReportUnavailable;
        if (superblock || usedBefore != Nvs::Lookup::Absent) return BootAction::ReportDamaged;
        return BootAction::Format;
    }

    /// The status after an upload that failed, once mounting the files was tried again. One that wrote
    /// nothing leaves the status from before it. But if the files worked then and can't be mounted now,
    /// they're out of reach until the restart, though not damaged.
    /// Storage that wasn't usable before doesn't become so without a restart: there may be a file it
    /// couldn't set aside, and what arrived may not have reached the flash to replace that yet.
    inline Storage::Status afterFailedUpload(const bool mounted, const bool written, const Storage::Status before) {
        if (written && !mounted) return Storage::Status::Damaged;
        if (!Storage::isUsable(before)) return before;
        if (!mounted) return Storage::Status::Unavailable;
        return written ? Storage::Status::Incomplete : before;
    }

    enum class Content : uint8_t { Valid, Bad, OutOfMemory };

    /// Parses a settings file, which always holds a JSON object. doc is left empty unless it's valid.
    inline Content parse(const std::string& content, JsonDocument& doc) {
        const DeserializationError error = deserializeJson(doc, content);
        if (!error && doc.is<JsonObject>()) return Content::Valid;
        doc.clear();
        return error == DeserializationError::NoMemory ? Content::OutOfMemory : Content::Bad;
    }
}

#endif
