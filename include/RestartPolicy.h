#pragma once

#ifndef _RESTARTPOLICY_h
#define _RESTARTPOLICY_h

#include <cstdint>

/// When the board gives up on the saved WiFi network, when it goes back to it, and when a restart
/// may happen. Not while new firmware is on probation (see FirmwareUpdate): the bootloader would
/// take the restart for a crash and go back to the previous one.
///
/// Only decisions, without Arduino, so they can be tested on a computer. Times are millis(), which
/// starts over after 49 days.
namespace RestartPolicy {
    /// How long new firmware has to run before it's accepted. Long enough for a crash shortly after
    /// start-up to still roll back
    constexpr uint32_t HealthyAfterMs = 30000;
    constexpr uint32_t JoinTimeoutMs = 15000;
    /// How long a web request that asked for a restart or an update gets to be answered first
    constexpr uint32_t AnswerDelayMs = 2000;
    /// The same after an update ended. A failed upload is only answered once the rest of it is in, and
    /// the server waits up to 3 s for more of it before it gives up on the connection
    constexpr uint32_t UpdateAnswerDelayMs = 3500;
    /// How long nobody has to be on the setup network before the saved one is tried again. After a
    /// power cut the router takes a few minutes to come back, so the board shouldn't wait much
    /// longer than that. Each try takes the setup network away for about half a minute, so it
    /// shouldn't be much shorter either.
    constexpr uint32_t SetupIdleMs = 3UL * 60 * 1000;
    /// How long nobody has to use the portal's page, whether or not a phone is on the setup network.
    /// Phones join networks they know by themselves, so one that was used for the setup before would
    /// otherwise keep the board there.
    /// Long enough to go and look up a password.
    constexpr uint32_t PortalUnusedMs = 10UL * 60 * 1000;

    /// Whether to go on trying to join a network. rejected is true when it turned the password down.
    /// On probation this lasts until the firmware can be accepted, so that failing to join never
    /// restarts the board before that.
    bool keepJoining(uint32_t startedMs, uint32_t now, bool rejected, bool onProbation);

    /// Whether setup mode should give the saved network another try. lastJoinedMs is when a phone was
    /// last on the setup network, lastUsedMs when somebody last used the portal's page, and both
    /// start out as when the setup network did.
    bool leaveSetupMode(bool networkSaved, bool phoneJoined, uint32_t lastJoinedMs, uint32_t lastUsedMs, uint32_t now);

    enum class RestartStep : uint8_t {
        /// Nothing to do yet: no restart was asked for, or it has to wait. Everything keeps running
        Wait,
        /// About to restart: say so and stop everything else
        Announce,
        Restart,
    };

    /// What to do about a restart asked for with SystemManager::scheduleRestart(). restartAtMs is
    /// its deadline, 0 for none. updateEndedMs is when the last update installed or failed: a restart
    /// that had to wait for it is overdue by then, but the update's request still needs its answer.
    RestartStep restartStep(uint32_t restartAtMs, bool onProbation, bool updateRunning, uint32_t updateEndedMs, uint32_t now);
}

#endif
