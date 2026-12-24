#pragma once

#ifndef _RESTARTPOLICY_h
#define _RESTARTPOLICY_h

#include <cstdint>

/// When the board gives up on the saved WiFi network and when it goes back to it. Both take a
/// restart (see WifiSetup), which must not happen while new firmware is on probation (see
/// FirmwareUpdate): the bootloader would take it for a crash and go back to the previous one.
///
/// Only decisions, without Arduino, so they can be tested on a computer. Times are millis(), which
/// starts over after 49 days.
namespace RestartPolicy {
    /// How long new firmware has to run before it's accepted. Long enough for a crash shortly after
    /// start-up to still roll back
    constexpr uint32_t HealthyAfterMs = 30000;
    constexpr uint32_t JoinTimeoutMs = 15000;
    /// How long nobody has to be on the setup network before the saved one is tried again. After a
    /// power cut the router takes a few minutes to come back, so the board shouldn't wait much
    /// longer than that. Each try takes the setup network away for about half a minute, so it
    /// shouldn't be much shorter either.
    constexpr uint32_t SetupIdleMs = 3UL * 60 * 1000;

    /// Whether to go on trying to join a network. rejected is true when it turned the password down.
    /// On probation this lasts until the firmware can be accepted, so that failing to join never
    /// restarts the board before that.
    bool keepJoining(uint32_t startedMs, uint32_t now, bool rejected, bool onProbation);

    /// Whether setup mode should give the saved network another try. lastUsedMs is when a phone was
    /// last on the setup network, or when the network started.
    bool leaveSetupMode(bool networkSaved, bool phoneJoined, uint32_t lastUsedMs, uint32_t now);
}

#endif
