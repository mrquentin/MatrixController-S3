#pragma once

#ifndef _MATRIX_CLOCK_h
#define _MATRIX_CLOCK_h

#include <cstdint>
#include <ctime>

/// The controller's clocks. Use these instead of time(), localtime() and mktime(): an app has no time
/// zone of its own, the controller applies the one from its settings.
namespace Clock {
    /// Milliseconds since the controller started. Starts over at 0 after 49 days.
    uint32_t millis();
    /// Milliseconds since 1970, or 0 while the time isn't known yet.
    int64_t epochMs();
    /// Seconds since 1970 as local time.
    tm localTime(int64_t epochSeconds);
    /// Local time to seconds since 1970. Whether summer time applies is found out, tm_isdst is ignored.
    int64_t toEpoch(const tm& local);
}

#endif
