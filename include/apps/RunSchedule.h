#pragma once

#ifndef _RUNSCHEDULE_h
#define _RUNSCHEDULE_h

#include <cstdint>

/// When a PeriodicTask runs its job next. Apart from the task so it can be tested off the board.
/// Returns the milliseconds left, 0 when the job is due. lastRunMs is when the last run ended.
constexpr uint32_t msUntilRun(const uint32_t nowMs, const uint32_t lastRunMs, const uint32_t intervalMs,
                              const bool requested) {
    // Unsigned, so it stays right when millis() starts over at 0
    const uint32_t elapsed = nowMs - lastRunMs;
    return requested || elapsed >= intervalMs ? 0 : intervalMs - elapsed;
}

#endif
