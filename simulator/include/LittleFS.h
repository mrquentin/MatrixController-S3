#pragma once
#include <algorithm>
#include <cstdint>
#include <fstream>

/// What goes wrong when the firmware saves a file, chosen on the simulator page.
enum class StorageFault : uint8_t { None, OpenFails, ShortWrite };
inline StorageFault storageFault = StorageFault::None;

// A file in Emscripten's in-memory filesystem, with the part of Arduino's File that ArduinoJson uses.
class File {
public:
    File() = default;
    File(const char* path, const std::ios::openmode mode) : stream(path, mode) {}
    explicit operator bool() const { return stream.is_open(); }
    int read() { return stream.get(); }
    size_t readBytes(char* data, const size_t length) { return stream.read(data, length).gcount(); }
    size_t write(const uint8_t byte) { return write(&byte, 1); }
    size_t write(const uint8_t* data, const size_t length) {
        const size_t written = std::min(length, room);
        room -= written;
        stream.write(reinterpret_cast<const char*>(data), written);
        return written;
    }
    void close() { stream.close(); }

private:
    std::fstream stream;
    // Opening for writing empties the file, and littlefs keeps nothing of a write that fails
    size_t room = storageFault == StorageFault::ShortWrite ? 0 : SIZE_MAX;
};

constexpr auto FILE_READ = std::ios::in;
constexpr auto FILE_WRITE = std::ios::out | std::ios::trunc;
inline struct {
    bool begin(bool, const char*, int, const char*) { return true; }
    File open(const char* path, const std::ios::openmode mode) {
        if (mode == FILE_WRITE && storageFault == StorageFault::OpenFails) return {};
        return {path, mode};
    }
} LittleFS;
