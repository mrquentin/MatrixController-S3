#include "Storage.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <Arduino.h>
#include <LittleFS.h>
#include <esp_partition.h>
#include "LittleFsLayout.h"
#include "Log.h"
#include "Nvs.h"
#include "StorageRules.h"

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
    // The status before the upload that is replacing the files
    Storage::Status beforeUpload = Storage::Status::Unavailable;

    // Set in NVS, which a files upload doesn't touch, once this board has had a working file system
    constexpr const char* NvsSpace = "storage";
    constexpr const char* UsedKey = "used";

    bool mount(const bool formatOnFail) {
        if (!LittleFS.begin(formatOnFail, MountPoint, MaxOpenFiles, PartitionLabel)) return false;
        // Tried again at the next boot if it can't be saved
        if (Nvs::find(NvsSpace, UsedKey) != Nvs::Lookup::Present) Nvs::write(NvsSpace, UsedKey, "1");
        return true;
    }

    /// Reads the start of the first two blocks, HeadLength bytes each.
    bool readHeads(uint8_t* first, uint8_t* second) {
        const esp_partition_t* partition =
            esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, PartitionLabel);
        return partition && esp_partition_read(partition, 0, first, LittleFsLayout::HeadLength) == ESP_OK
            && esp_partition_read(partition, LittleFsLayout::BlockSize, second, LittleFsLayout::HeadLength) == ESP_OK;
    }

    // Far more than all settings take. A damaged file could claim any size, and running out of memory
    // on it at every boot would leave no way to replace it
    constexpr size_t MaxFileLength = 32 * 1024;

    /// Reads a whole file. Returns 0, or the errno of what went wrong.
    int readFile(const std::string& path, std::string& content) {
        FILE* file = fopen(path.c_str(), "r");
        if (!file) return errno;
        char buffer[256];
        size_t length;
        while (content.size() <= MaxFileLength && (length = fread(buffer, 1, sizeof(buffer), file)) > 0) {
            content.append(buffer, length);
        }
        const int error = ferror(file) ? errno : content.size() > MaxFileLength ? EFBIG : 0;
        fclose(file);
        return error;
    }

    /// Uses stdio rather than LittleFS's File: that one buffers what it's given and doesn't tell when
    /// writing it out fails, e.g. because the flash is full. The fsync() isn't only for the power's sake:
    /// a file whose fclose() is the first to fail stays open in esp_littlefs, and can't be replaced again.
    bool writeFile(const std::string& path, const void* data, const size_t size) {
        FILE* file = fopen(path.c_str(), "w");
        if (!file) return false;
        const bool written = fwrite(data, 1, size, file) == size
            && fflush(file) == 0 && fsync(fileno(file)) == 0;
        return fclose(file) == 0 && written;
    }

    bool replaceFile(const char* path, const void* data, const size_t size) {
        const std::string target = std::string(MountPoint) + path;
        const std::string temporary = target + ".tmp";

        std::lock_guard lock(mutex);
        if (!Storage::isUsable(current)) {
            LOGF("Storage: %s, %s not saved\n", Storage::statusName(), path);
            return false;
        }
        // LittleFS renames over an existing file in one step, so there's always a complete one
        if (writeFile(temporary, data, size) && rename(temporary.c_str(), target.c_str()) == 0) return true;
        LOGF("Storage: failed to save %s: %s\n", path, strerror(errno));
        ::remove(temporary.c_str());
        return false;
    }
}

namespace Storage {
    void begin() {
        std::lock_guard lock(mutex);
        const bool mounted = mount(false);
        uint8_t first[LittleFsLayout::HeadLength];
        uint8_t second[LittleFsLayout::HeadLength];
        const bool readable = !mounted && readHeads(first, second);
        const bool superblock = readable && LittleFsLayout::hasSuperblock(first, second);

        switch (StorageRules::atBoot(mounted, readable, superblock, Nvs::find(NvsSpace, UsedKey))) {
            case StorageRules::BootAction::Use:
                current = Status::Ok;
                break;
            case StorageRules::BootAction::Format:
                LOGF("Storage: no file system yet, formatting\n");
                current = mount(true) ? Status::Ok : Status::Unavailable;
                break;
            case StorageRules::BootAction::ReportDamaged:
                current = Status::Damaged;
                break;
            case StorageRules::BootAction::ReportUnavailable:
                current = Status::Unavailable;
                break;
        }
        LOGF("Storage: %s\n", statusName());
    }

    bool load(const char* path, JsonDocument& doc) {
        std::lock_guard lock(mutex);
        if (!isUsable(current)) return false;

        const std::string fullPath = std::string(MountPoint) + path;
        std::string content;
        const int error = readFile(fullPath, content);
        if (error == ENOENT) {
            LOGF("Storage: no %s\n", path);
            return false;
        }
        // What can't be read for another reason than memory is as bad as what can't be parsed
        const StorageRules::Content result = error == 0 ? StorageRules::parse(content, doc)
            : error == ENOMEM ? StorageRules::Content::OutOfMemory : StorageRules::Content::Bad;
        if (result == StorageRules::Content::Valid) return true;

        if (result == StorageRules::Content::Bad && rename(fullPath.c_str(), (fullPath + ".bad").c_str()) == 0) {
            LOGF("Storage: %s is unreadable, kept as %s.bad\n", path, path);
            current = Status::BadFile;
        } else {
            LOGF("Storage: can't read %s or set it aside, not saving anything until the restart\n", path);
            current = Status::Unavailable;
        }
        return false;
    }

    bool save(const char* path, const JsonDocument& doc) {
        // Out of memory: the document misses whatever didn't fit
        if (doc.overflowed()) {
            LOGF("Storage: not enough memory to save %s\n", path);
            return false;
        }
        std::string json;
        serializeJson(doc, json);
        // It couldn't be read back
        if (json.size() > MaxFileLength) {
            LOGF("Storage: %s is too large to save\n", path);
            return false;
        }
        return replaceFile(path, json.data(), json.size());
    }

    uint8_t* loadFile(const char* path, const size_t maxSize, size_t& size) {
        std::lock_guard lock(mutex);
        size = 0;
        if (!isUsable(current)) return nullptr;
        FILE* file = fopen((std::string(MountPoint) + path).c_str(), "rb");
        if (!file) return nullptr;
        fseek(file, 0, SEEK_END);
        const long length = ftell(file);
        rewind(file);
        const size_t wanted = length > 0 ? std::min(static_cast<size_t>(length), maxSize) : 0;
        // Until it's read, for when there is no memory for it
        size = wanted;
        auto* data = wanted > 0 ? static_cast<uint8_t*>(heap_caps_malloc(wanted, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)) : nullptr;
        if (data && fread(data, 1, wanted, file) != wanted) {
            LOGF("Storage: can't read %s\n", path);
            size = 0;
            free(data);
            data = nullptr;
        }
        fclose(file);
        return data;
    }

    bool saveFile(const char* path, const uint8_t* data, const size_t size) {
        return replaceFile(path, data, size);
    }

    void removeFile(const char* path) {
        std::lock_guard lock(mutex);
        if (isUsable(current)) ::remove((std::string(MountPoint) + path).c_str());
    }

    bool exists(const char* path) {
        std::lock_guard lock(mutex);
        // Not access(), which esp_littlefs doesn't have
        struct stat file;
        return isUsable(current) && stat((std::string(MountPoint) + path).c_str(), &file) == 0;
    }

    std::vector<std::string> listFiles(const char* prefix) {
        std::lock_guard lock(mutex);
        std::vector<std::string> files;
        DIR* folder = isUsable(current) ? opendir(MountPoint) : nullptr;
        if (!folder) return files;
        while (const dirent* entry = readdir(folder)) {
            if (strncmp(entry->d_name, prefix, strlen(prefix)) == 0) files.push_back(std::string("/") + entry->d_name);
        }
        closedir(folder);
        return files;
    }

    size_t freeBytes() {
        std::lock_guard lock(mutex);
        return isUsable(current) ? LittleFS.totalBytes() - LittleFS.usedBytes() : 0;
    }

    void close() {
        std::lock_guard lock(mutex);
        beforeUpload = current;
        current = Status::Replacing;
        LittleFS.end();
    }

    void reopenAfterFailedUpload(const bool written) {
        std::lock_guard lock(mutex);
        current = StorageRules::afterFailedUpload(mount(false), written, beforeUpload);
        LOGF("Storage: %s after the failed upload\n", statusName());
    }

    Status status() {
        return current;
    }

    const char* statusName() {
        switch (status()) {
            case Status::Ok: return "ok";
            case Status::BadFile: return "badFile";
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
                return "Applied, but couldn't be saved: the files are being replaced. Try again once the upload has finished";
            case Status::Damaged:
            case Status::Unavailable:
                return "Applied, but couldn't be saved: the storage isn't working, see the Status page";
            default:
                return "Applied, but couldn't be saved: lost at the next restart";
        }
    }
}
