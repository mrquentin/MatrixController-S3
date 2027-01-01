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

/// A document in PSRAM that holds only so much, for what comes from somewhere else: past that, reading it
/// fails with DeserializationError::NoMemory instead of using up the board's memory.
class LimitedJson final : private ArduinoJson::Allocator {
public:
    explicit LimitedJson(const size_t maxBytes) : _left(maxBytes), doc(this) {}
    LimitedJson(const LimitedJson&) = delete;
    LimitedJson& operator=(const LimitedJson&) = delete;

private:
    // Each block starts with its size
    static constexpr size_t Header = 8;
    void* allocate(const size_t size) override { return reallocate(nullptr, size); }
    void deallocate(void* pointer) override {
        if (!pointer) return;
        size_t* block = blockOf(pointer);
        _left += *block;
        free(block);
    }
    void* reallocate(void* pointer, const size_t size) override {
        size_t* old = pointer ? blockOf(pointer) : nullptr;
        const size_t oldSize = old ? *old : 0;
        if (size > oldSize && size - oldSize > _left) return nullptr;
        auto* block = static_cast<size_t*>(heap_caps_realloc(old, size + Header, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (!block) return nullptr;
        *block = size;
        _left = _left + oldSize - size;
        return reinterpret_cast<uint8_t*>(block) + Header;
    }
    static size_t* blockOf(void* pointer) { return reinterpret_cast<size_t*>(static_cast<uint8_t*>(pointer) - Header); }

    size_t _left;

public:
    // Last, as it uses the rest
    JsonDocument doc;
};

#endif
