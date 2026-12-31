#pragma once

#ifndef _PSRAMJSON_h
#define _PSRAMJSON_h

#include <cstring>
#include <Arduino.h>
#include <ArduinoJson.h>

/// Memory for documents that may be large: JsonDocument doc(PsramJson::allocator()). An ordinary document
/// is made of small blocks, which malloc() takes from the internal memory that WiFi and TLS need.
class PsramJson final : public ArduinoJson::Allocator {
public:
    static Allocator* allocator() {
        static PsramJson instance;
        return &instance;
    }
    void* allocate(const size_t size) override { return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
    void deallocate(void* pointer) override { free(pointer); }
    void* reallocate(void* pointer, const size_t size) override {
        return heap_caps_realloc(pointer, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
};

#endif
