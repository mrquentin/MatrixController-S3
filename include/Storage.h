#pragma once

#ifndef _STORAGE_h
#define _STORAGE_h

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <ArduinoJson.h>

/// The files on LittleFS: JSON ones with the settings, and the packages of the installed apps. All file access goes through here, so that a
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

    /// Reads the first maxSize bytes of a file into PSRAM, for free(), and sets size to how many there are.
    /// Returns nullptr if that's not possible. size is then how much memory it lacked, 0 if the file is the problem.
    [[nodiscard]] uint8_t* loadFile(const char* path, size_t maxSize, size_t& size);
    /// Writes a file in one step, like save(): it's there with all of data, or as before.
    [[nodiscard]] bool saveFile(const char* path, const uint8_t* data, size_t size);
    void removeFile(const char* path);
    [[nodiscard]] bool exists(const char* path);
    /// The paths of the files at the top whose names start with prefix.
    [[nodiscard]] std::vector<std::string> listFiles(const char* prefix);
    /// 0 when nothing can be saved
    [[nodiscard]] size_t freeBytes();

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
