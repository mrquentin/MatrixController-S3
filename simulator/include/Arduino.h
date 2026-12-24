#pragma once
#include <cstdint>
#include <string>

uint32_t millis();

struct String : std::string {
    using std::string::string;
    using std::string::operator=;
    explicit String(int value) : std::string(std::to_string(value)) {}
    size_t write(uint8_t byte) { push_back(byte); return 1; }
    size_t write(const uint8_t* data, size_t length) {
        append(reinterpret_cast<const char*>(data), length);
        return length;
    }
};
