#pragma once

#ifndef _RESETHISTORY_h
#define _RESETHISTORY_h

#include <cstddef>
#include <string>
#include <ArduinoJson.h>

/// The board's last restarts, newest first. Each is an object like
///   {"reason": "PANIC", "fault": true, "version": "v1.2.0", "app": "weather", "ranSeconds": 5400, "time": 1767350000,
///    "heapFree": 90000, "heapLowest": 40000, "heapLargest": 50000, "psramFree": 900000, "note": "...",
///    "crash": {"what": "LoadProhibited", "task": "apps-http", "otherTask": "loopTask", "core": 0, "backtrace": ["0x42001234", ...]}, "log": "..."}
/// Only reason and fault are always there: after a power cut the rest is lost. All but these two are about the
/// time before the restart.
///
/// Without Arduino, so it can be tested on a computer.
namespace ResetHistory {
    constexpr size_t MaxEntries = 10;
    /// Only the newest faults keep the log from before them, which is the largest part
    constexpr size_t MaxLogs = 3;

    /// Puts entry first, and drops what's too old.
    void add(JsonDocument& history, JsonObjectConst entry);
    /// For people to read, and for scripts/decode_crash.py.
    std::string describe(JsonArrayConst history);
}

#endif
