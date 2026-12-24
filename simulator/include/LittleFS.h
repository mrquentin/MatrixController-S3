#pragma once
#include <sys/stat.h>

// Emscripten's in-memory filesystem, which always works. The simulated faults are in simulator/storage.cpp.
inline struct {
    bool begin(bool, const char* mountPoint, int, const char*) {
        mkdir(mountPoint, 0777);  // there already after the first time
        return true;
    }
    void end() {}
} LittleFS;
