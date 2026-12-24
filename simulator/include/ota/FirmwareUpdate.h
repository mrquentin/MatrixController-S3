#pragma once
#include <cstddef>
#include <cstdint>
#include <ArduinoJson.h>

/// The simulator never updates its firmware, so it's never on probation either.
struct FirmwareUpdate {
    enum class State { Idle, Running, Installed };
    State state() const { return State::Idle; }
    uint32_t endedMs() const { return 0; }
    bool replacesFiles() const { return false; }
    static void confirmWhenHealthy(uint32_t) {}
    static bool onProbation() { return false; }
};
