#pragma once

#ifndef _CRASHRECORD_h
#define _CRASHRECORD_h

#include <cstdint>
#include <ArduinoJson.h>

/// What the board was doing, kept in memory that survives a restart but not a power cut: how it was a moment ago,
/// and where it crashed. The panic handler fills in the latter (see the -Wl,--wrap flags in platformio.ini).
namespace CrashRecord {
    struct Vitals {
        uint32_t ranSeconds;
        /// Unix time, 0 when the clock isn't set
        uint32_t time;
        uint32_t heapFree;
        uint32_t heapLowest;
        uint32_t heapLargest;
        uint32_t psramFree;
        char app[36];
        char version[40];
    };

    /// Adds what the previous start left to entry, in the form of ResetHistory, and forgets it. Nothing if there
    /// was a power cut. Call once, before the others.
    void take(JsonObject entry);
    /// How the board is now. Often, as the last call is what's known after a crash.
    void update(const Vitals& vitals);
    /// Why the firmware is about to restart itself.
    void note(const char* text);
}

#endif
