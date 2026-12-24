#pragma once
#include <fstream>

// AppManager reads and writes the Emscripten in-memory filesystem.
using File = std::fstream;
constexpr auto FILE_READ = std::ios::in;
constexpr auto FILE_WRITE = std::ios::out | std::ios::trunc;
inline struct {
    File open(const char* path, std::ios::openmode mode) { return File(path, mode); }
} LittleFS;
