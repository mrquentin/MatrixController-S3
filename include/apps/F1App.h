#pragma once

#ifndef _F1APP_h
#define _F1APP_h

#include <mutex>
#include <string>
#include "apps/App.h"
#include "apps/F1Events.h"
#include "apps/F1SeasonFeed.h"
#include "apps/F1Timing.h"
#include "apps/PeriodicTask.h"

/// Live F1 timing from a MultiViewer instance on the local network, read through its GraphQL API: the order
/// with gaps and tyres in races and sprints, best laps and the time left in practice and qualifying, flags,
/// pit lane closures, overtakes and battles. Between sessions, or without MultiViewer, it counts down to the
/// next session and shows its track, the standings and the last result.
class F1App final : public App {
public:
    F1App();

    [[nodiscard]] const char* id() const override { return "f1"; }
    [[nodiscard]] const char* name() const override { return "F1"; }

    void settings(AppSettings& settings) override;

    void activate() override;
    void deactivate() override;
    void render(IDisplay& display, uint32_t nowMs) override;

private:
    enum class Status : uint8_t { NotConfigured, Connecting, Unreachable, NoSession, Live };

    // Background task
    void poll();

    /// Drops the answer to a request already underway, and takes the flag in the next answer as
    /// one that was already out. Call with _mutex locked.
    void startOver();
    /// True once _state is too old to show. Call with _mutex locked.
    [[nodiscard]] bool isStale(uint32_t nowMs) const;

    // All called with _mutex locked
    void renderLive(IDisplay& display, uint32_t nowMs);
    /// Draws the overtake or battle whose turn it is. Returns false if there is none.
    bool renderEvent(IDisplay& display, uint32_t nowMs);
    /// Draws one of the screens between sessions. Returns false if there is nothing to show (yet).
    bool renderBetween(IDisplay& display, uint32_t nowMs);
    [[nodiscard]] int32_t places() const;
    /// Which of count screens it is the turn of.
    [[nodiscard]] int screenAt(uint32_t sinceMs, uint32_t nowMs, int count) const;

    F1SeasonFeed _season;
    PeriodicTask _task;

    // Shared between the task and the other methods, guarded by _mutex
    mutable std::mutex _mutex;
    std::string _host;
    int32_t _port = 10101;
    bool _active = false;
    std::string _places = "5";
    std::string _gaps = "interval";
    std::string _screenSeconds = "10";
    bool _alerts = true;
    bool _showCountdown = true;
    bool _showTrack = true;
    bool _showDrivers = true;
    bool _showTeams = true;
    bool _showResult = true;
    uint32_t _generation = 0;     // bumped by startOver(), to drop answers from before it
    bool _answered = false;       // whether MultiViewer answered since startOver()
    Status _status = Status::NotConfigured;
    F1::LiveState _state;         // the last live answer
    F1::RaceWatcher _watcher;

    // Flag changes, tracked on the render side to show new flags full screen for a moment
    F1::Flag _flag = F1::Flag::None;
    bool _flagKnown = false;      // false until the first live answer is drawn, whose flag is not "new"
    uint32_t _flagChangedMs = 0;

    // The rest is for the render side too
    F1::RaceEvent _event;         // the overtake or battle that is full screen
    bool _eventShown = false;
    uint32_t _eventSinceMs = 0;
    bool _overKnown = false;      // whether the session is over, and since when it was seen to be
    uint32_t _overSinceMs = 0;
    bool _betweenShown = false;   // whether the screens between sessions are up, and since when
    uint32_t _betweenSinceMs = 0;
};

#endif
