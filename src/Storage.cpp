#include "Storage.h"

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <unistd.h>
#include <LittleFS.h>
#include <esp_partition.h>
#include "LittleFsLayout.h"
#include "Log.h"

namespace {
    constexpr const char* MountPoint = "/littlefs";
    constexpr uint8_t MaxOpenFiles = 10;
    // The Matrix Portal's partition table (partitions-8MB-tinyuf2.csv) has no "spiffs" partition,
    // which is LittleFS's default label. Its data partition is "ffat", where uploadfs writes the image
    constexpr const char* PartitionLabel = "ffat";

    // Held while files are used and while mounting or unmounting, never while an upload runs: saves
    // are then refused by the status instead of waiting for it. Nothing is called with it held that
    // could wait for another task
    std::mutex mutex;
    std::atomic<Storage::Status> current{Storage::Status::Unavailable};
    // Stays set until the restart: a later upload that fails early doesn't bring the files back
    bool partlyWritten = false;

    bool mount(const bool formatOnFail) {
        return LittleFS.begin(formatOnFail, MountPoint, MaxOpenFiles, PartitionLabel);
    }

    bool isMounted() {
        const Storage::Status status = current;
        return status == Storage::Status::Ok || status == Storage::Status::Incomplete;
    }

    /// Finds out what to do about a file system that doesn't mount, from what's in the flash.
    Storage::Status recover() {
        const esp_partition_t* partition =
            esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, PartitionLabel);
        uint8_t first[LittleFsLayout::HeadLength];
        uint8_t second[LittleFsLayout::HeadLength];
        if (!partition || esp_partition_read(partition, 0, first, sizeof(first)) != ESP_OK
            || esp_partition_read(partition, LittleFsLayout::BlockSize, second, sizeof(second)) != ESP_OK) {
            LOGF("Storage: can't read the \"%s\" partition, running without storage\n", PartitionLabel);
            return Storage::Status::Unavailable;
        }
        if (LittleFsLayout::hasSuperblock(first, second)) {
            LOGF("Storage: damaged, running without it. Not formatted, as its files may be recoverable\n");
            return Storage::Status::Damaged;
        }

        LOGF("Storage: no file system yet, formatting\n");
        if (mount(true)) return Storage::Status::Ok;
        LOGF("Storage: formatting failed, running without storage\n");
        return Storage::Status::Unavailable;
    }

    /// Uses stdio rather than LittleFS's File: that one buffers what it's given and doesn't tell when
    /// writing it out fails, e.g. because the flash is full. The fsync() isn't only for the power's sake:
    /// a file whose fclose() is the first to fail stays open in esp_littlefs, and can't be replaced again.
    bool writeFile(const std::string& path, const std::string& content) {
        FILE* file = fopen(path.c_str(), "w");
        if (!file) return false;
        const bool written = fwrite(content.data(), 1, content.size(), file) == content.size()
            && fflush(file) == 0 && fsync(fileno(file)) == 0;
        return fclose(file) == 0 && written;
    }
}

namespace Storage {
    void begin() {
        std::lock_guard lock(mutex);
        current = mount(false) ? Status::Ok : recover();
    }

    bool load(const char* path, JsonDocument& doc) {
        std::lock_guard lock(mutex);
        if (!isMounted()) return false;

        File file = LittleFS.open(path, FILE_READ);
        if (!file) {
            LOGF("Storage: no %s\n", path);
            return false;
        }
        const DeserializationError error = deserializeJson(doc, file);
        file.close();
        if (error) LOGF("Storage: failed to read %s: %s\n", path, error.c_str());
        return !error;
    }

    bool save(const char* path, const JsonDocument& doc) {
        // Out of memory: the document misses whatever didn't fit
        if (doc.overflowed()) {
            LOGF("Storage: not enough memory to save %s\n", path);
            return false;
        }
        std::string json;
        serializeJson(doc, json);
        const std::string target = std::string(MountPoint) + path;
        const std::string temporary = target + ".tmp";

        std::lock_guard lock(mutex);
        if (!isMounted()) {
            LOGF("Storage: %s, %s not saved\n", statusName(), path);
            return false;
        }
        // LittleFS renames over an existing file in one step, so there's always a complete one
        if (writeFile(temporary, json) && rename(temporary.c_str(), target.c_str()) == 0) return true;
        LOGF("Storage: failed to save %s: %s\n", path, strerror(errno));
        ::remove(temporary.c_str());
        return false;
    }

    void closeForUpload() {
        std::lock_guard lock(mutex);
        current = Status::Replacing;
        LittleFS.end();
    }

    void reopenAfterFailedUpload(const bool written) {
        std::lock_guard lock(mutex);
        if (written) partlyWritten = true;
        if (!mount(false)) {
            LOGF("Storage: can't be mounted after the failed upload\n");
            current = Status::Damaged;
        } else {
            current = partlyWritten ? Status::Incomplete : Status::Ok;
        }
    }

    Status status() {
        return current;
    }

    const char* statusName() {
        switch (status()) {
            case Status::Ok: return "ok";
            case Status::Incomplete: return "incomplete";
            case Status::Damaged: return "damaged";
            case Status::Replacing: return "replacing";
            case Status::Unavailable: break;
        }
        return "unavailable";
    }

    const char* notSavedMessage() {
        switch (status()) {
            case Status::Replacing:
                return "Applied, but couldn't be saved: the files are being replaced. Try again after the restart";
            case Status::Damaged:
            case Status::Unavailable:
                return "Applied, but couldn't be saved: the storage isn't working, see the Status page";
            default:
                return "Applied, but couldn't be saved: lost at the next restart";
        }
    }
}
