#include "Log.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <Arduino.h>
#include "diag/LogRing.h"

namespace {
    std::atomic<bool> enabled{true};

    using Recent = LogRing<32 * 1024>;
    std::mutex mutex;
    Recent* recent = nullptr;  // in PSRAM
    // Survives a restart, but not the power going off: then it holds anything
    RTC_NOINIT_ATTR LogRing<3 * 1024> kept;
    bool keeping = false;
    bool lineStarts = true;
    std::string before;
    uint32_t boot = 0;
}

namespace Log {
    void begin() {
        std::lock_guard lock(mutex);
        if (kept.isValid()) before = kept.tail();
        kept.clear();
        keeping = true;
        recent = static_cast<Recent*>(heap_caps_malloc(sizeof(Recent), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (recent) recent->clear();
        boot = esp_random();
    }

    void setEnabled(const bool on) {
        enabled = on;
    }

    void printf(const char* format, ...) {
        // The time since the start, and what there is to say
        char time[16], line[256];
        const uint32_t now = millis();
        snprintf(time, sizeof(time), "%6u.%03u ", static_cast<unsigned>(now / 1000), static_cast<unsigned>(now % 1000));
        va_list args;
        va_start(args, format);
        const int length = vsnprintf(line, sizeof(line), format, args);
        va_end(args);
        if (length <= 0) return;
        const size_t size = std::min<size_t>(length, sizeof(line) - 1);
        // Cut off
        if (size < static_cast<size_t>(length)) line[size - 1] = '\n';

        // Some lines are logged in parts
        bool starts;
        {
            std::lock_guard lock(mutex);
            starts = lineStarts;
            lineStarts = line[size - 1] == '\n';
            const size_t timeSize = starts ? strlen(time) : 0;
            if (recent) {
                recent->append(time, timeSize);
                recent->append(line, size);
            }
            if (keeping) {
                kept.append(time, timeSize);
                kept.append(line, size);
            }
        }
        if (!enabled) return;
        if (starts) Serial.print(time);
        Serial.print(line);
    }

    std::string read(uint32_t& from, const size_t maxLength) {
        std::lock_guard lock(mutex);
        if (recent) return recent->read(from, maxLength);
        return keeping ? kept.read(from, maxLength) : std::string();
    }

    uint32_t bootId() {
        return boot;
    }

    std::string beforeRestart(const size_t maxLength) {
        std::lock_guard lock(mutex);
        std::string text;
        text.swap(before);
        if (text.size() <= maxLength) return text;
        const size_t line = text.find('\n', text.size() - maxLength);
        return line == std::string::npos ? std::string() : text.substr(line + 1);
    }
}
