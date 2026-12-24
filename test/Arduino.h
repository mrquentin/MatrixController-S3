#pragma once

#include <cstdint>
#include <string>

/// The little of Arduino that code under test uses. Tests that need the time define millis().
uint32_t millis();

struct String : std::string {
    using std::string::string;
    using std::string::operator=;
    explicit String(const int value) : std::string(std::to_string(value)) {}
    // What ArduinoJson writes to
    size_t write(const uint8_t byte) { push_back(static_cast<char>(byte)); return 1; }
    size_t write(const uint8_t* data, const size_t length) {
        append(reinterpret_cast<const char*>(data), length);
        return length;
    }
};
