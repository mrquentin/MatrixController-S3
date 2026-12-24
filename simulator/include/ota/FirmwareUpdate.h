#pragma once
#include <cstddef>
#include <cstdint>
#include <ArduinoJson.h>

/// The simulator never updates its firmware.
struct FirmwareUpdate {
    enum class State { Idle, Installed };
    State state() const { return State::Idle; }
    bool replacesFiles() const { return false; }
    static void confirmWhenHealthy(uint32_t) {}
};
