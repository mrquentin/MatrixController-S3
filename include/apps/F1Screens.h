#pragma once

#ifndef _F1SCREENS_h
#define _F1SCREENS_h

#include <cstdint>
#include "apps/F1Events.h"
#include "apps/F1Season.h"
#include "apps/F1Timing.h"
#include "display/IDisplay.h"

/// Draws the F1 app's screens on a cleared 128 x 64 display. Only drawing: what to show, and when, is up to F1App.
namespace F1 {
    /// Rows in every table; longer ones are shown a page at a time.
    constexpr int RowsPerPage = 5;

    // While a session is live. The strip at the bottom is drawn separately
    void drawRaceTable(IDisplay& display, const LiveState& state, int page, bool gapsToLeader);
    /// Practice and qualifying: best laps, and the time left at board time nowMs.
    void drawTimesTable(IDisplay& display, const LiveState& state, int page, uint32_t nowMs);
    /// A session of an unknown kind: its name and clock.
    void drawPlainSession(IDisplay& display, const LiveState& state, uint32_t nowMs);

    // The strip under the live screens: one of these, or nothing
    void drawFlagStrip(IDisplay& display, Flag flag);
    void drawPitStrip(IDisplay& display, PitLane pit);
    void drawBattleStrip(IDisplay& display, const RaceEvent& battle);

    // Full screen, for a moment
    void drawFlagAlert(IDisplay& display, Flag flag, const LiveState& state);
    void drawFinish(IDisplay& display, const LiveState& state);
    void drawEvent(IDisplay& display, const RaceEvent& event);

    // Between sessions. Times are shown in the board's time zone
    void drawCountdown(IDisplay& display, const Season& season, const Session& next, int64_t nowMs);
    /// The circuit of the next Grand Prix, as from nextTrack().
    void drawTrack(IDisplay& display, const Circuit& track, const Season& season, int64_t nowMs);
    void drawStandings(IDisplay& display, const char* title, const Standings& standings, int page, const Season& season, int64_t nowMs);
    void drawResult(IDisplay& display, int page, const Season& season, int64_t nowMs);
}

#endif
