#pragma once
#include <cstddef>
#include <sys/stat.h>

// Emscripten's in-memory filesystem, which always works. The simulated faults are in simulator/storage.cpp.
inline struct {
    bool begin(bool, const char* mountPoint, int, const char*) {
        mkdir(mountPoint, 0777);  // there already after the first time
        return true;
    }
    void end() {}
    size_t totalBytes() { return 3776 * 1024; }
    size_t usedBytes() { return 512 * 1024; }
} LittleFS;
