#pragma once

#ifndef _STORAGE_h
#define _STORAGE_h

#include <cstdint>
#include <ArduinoJson.h>

/// The JSON files the settings are kept in, on LittleFS. All file access goes through here, so that a
/// file system update can stop it while the flash underneath is rewritten. Safe to use from any task.
namespace Storage {
    enum class Status : uint8_t {
        Ok,
        /// Works, but a settings file couldn't be parsed at boot. It was set aside with ".bad" added to
        /// its name, and its settings are back to the defaults
        BadFile,
        /// Works, but a files upload stopped part way: the saved files may be missing or unreadable
        Incomplete,
        /// Holds, or has held, a LittleFS that can't be mounted. Left alone, its files may be recoverable
        Damaged,
        /// Can't be read, or couldn't be formatted
        Unavailable,
        /// A files upload is writing over it, or the board is about to restart
        Replacing,
    };

    /// True if files can be read and saved with this status.
    constexpr bool isUsable(const Status status) {
        return status == Status::Ok || status == Status::BadFile || status == Status::Incomplete;
    }

    /// Mounts the file system. Formats it first when there has never been one, as on a board flashed
    /// without uploadfs. Call once at boot.
    void begin();

    /// Reads a file into doc. Returns false, with the reason logged, if there's nothing usable in it.
    /// A file that exists is never left where the next save() would replace it: a bad one is renamed,
    /// and if that or reading it isn't possible, storage is unavailable until the restart.
    bool load(const char* path, JsonDocument& doc);
    /// Writes doc to a file. When that fails, or the power does, the file keeps what it had.
    [[nodiscard]] bool save(const char* path, const JsonDocument& doc);

    /// Waits for a file being read or written, then unmounts. From here on nothing is read or saved.
    /// Call before a files upload writes to the flash, and before a restart.
    void close();
    /// Goes back to using the files after an upload that failed. written tells whether it may have
    /// changed the flash. Never formats: what's left is reported by status().
    void reopenAfterFailedUpload(bool written);

    [[nodiscard]] Status status();
    /// status() for the web UI: "ok", "badFile", "incomplete", "damaged", "unavailable" or "replacing"
    [[nodiscard]] const char* statusName();
    /// What to answer when settings were applied but save() failed
    [[nodiscard]] const char* notSavedMessage();
}

#endif
