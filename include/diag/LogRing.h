#pragma once

#ifndef _LOGRING_h
#define _LOGRING_h

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

/// The last Size bytes of the log. Has no constructor, so that it can be in memory that keeps its content over a
/// restart: call clear() unless isValid(). Every byte has a position, counted from the first one ever added,
/// so a reader can ask for what came after the part it has.
template <size_t Size>
struct LogRing {
    static constexpr uint32_t Marker = 0x4C4F4752;  // "LOGR"

    uint32_t marker;
    uint32_t end;  // position after the last byte
    char data[Size];

    void clear() {
        end = 0;
        marker = Marker;
    }
    [[nodiscard]] bool isValid() const { return marker == Marker; }
    /// The oldest position that is still there
    [[nodiscard]] uint32_t start() const { return end > Size ? end - Size : 0; }

    void append(const char* text, const size_t length) {
        for (size_t i = 0; i < length; ++i) {
            const auto c = static_cast<unsigned char>(text[i]);
            // Others can't be in JSON as they are
            data[end % Size] = c >= ' ' || c == '\n' ? text[i] : ' ';
            ++end;
        }
    }

    /// Up to maxLength bytes from position from on, which is moved to where they really start: later if the older
    /// ones are gone, then at a whole line, and at the oldest if there is no such position yet.
    [[nodiscard]] std::string read(uint32_t& from, const size_t maxLength = Size) const {
        if (from > end || from < start()) {
            from = start();
            if (from > 0) {
                while (from < end && data[from % Size] != '\n') ++from;
                if (from < end) ++from;
            }
        }
        const size_t length = std::min<size_t>(end - from, maxLength);
        std::string text(length, '\0');
        for (size_t i = 0; i < length; ++i) text[i] = data[(from + i) % Size];
        return text;
    }
    /// The last maxLength bytes at most, from a whole line on unless it's everything.
    [[nodiscard]] std::string tail(const size_t maxLength = Size) const {
        uint32_t from = 0;
        std::string text = read(from);
        if (text.size() <= maxLength) return text;
        const size_t line = text.find('\n', text.size() - maxLength);
        return line == std::string::npos ? std::string() : text.substr(line + 1);
    }
};

#endif
