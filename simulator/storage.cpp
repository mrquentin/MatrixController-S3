// The firmware's own src/Storage.cpp, whose writes fail as chosen on the simulator page.
#include <cerrno>
#include <cstdio>
#include "faults.h"

StorageFault storageFault = StorageFault::None;

static FILE* openFile(const char* path, const char* mode) {
    if (*mode == 'w' && storageFault == StorageFault::OpenFails) {
        errno = EIO;
        return nullptr;
    }
    return fopen(path, mode);
}

static size_t writeToFile(const void* data, const size_t size, const size_t count, FILE* file) {
    if (storageFault == StorageFault::Full) {
        errno = ENOSPC;
        return 0;
    }
    return fwrite(data, size, count, file);
}

#define fopen openFile
#define fwrite writeToFile
#include "../src/Storage.cpp"
