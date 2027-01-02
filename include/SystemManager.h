#pragma once

#ifndef _SYSTEMMANAGER_h
#define _SYSTEMMANAGER_h

#include <atomic>
#include <cstdint>
#include <string>
#include <ArduinoJson.h>
#include "RestartPolicy.h"

class SystemManager {
public:
    /// Writes the board's state for the web UI's status page: WiFi, memory, chip, uptime, last reset.
    void describe(JsonObject out) const;

    /// Why the chip last restarted, e.g. "POWER_ON"
    static const char* resetReason();
    /// Whether nobody asked for that: a crash, a hang, or the supply sagging
    static bool wasFault();

    /// Asks for a restart after at least delayMs, so the web request that asked for it can still be
    /// answered. It takes longer while new firmware is on probation or an update is running (see
    /// RestartPolicy::restartStep). note is shown on the panel before it happens (e.g. the network
    /// about to be joined). Safe to call from any task; the restart itself happens in loop().
    void scheduleRestart(const std::string& note, uint32_t delayMs = RestartPolicy::AnswerDelayMs);
    /// millis() from which to restart, 0 when none is scheduled
    [[nodiscard]] uint32_t restartAtMs() const { return _restartAtMs; }
    /// Only read once restartAtMs() isn't 0; it doesn't change after that
    [[nodiscard]] const std::string& restartNote() const { return _restartNote; }

private:
    // Set by the first request, which alone writes the two below
    std::atomic<bool> _restartClaimed{false};
    std::string _restartNote;
    std::atomic<uint32_t> _restartAtMs{0};
};

#endif
