#pragma once

#ifndef _F1SEASONFEED_h
#define _F1SEASONFEED_h

#include <functional>
#include <string>
#include "F1Season.h"
#include "matrix/Http.h"
#include "matrix/PeriodicJob.h"

/// Keeps F1::Season up to date while enabled. None of its sources need an account.
class F1SeasonFeed {
public:
    F1SeasonFeed();

    void setEnabled(bool enabled);
    /// The latest data. Changes between frames.
    [[nodiscard]] const F1::Season& season() const { return _season; }

private:
    /// Gets whether a fetch got what it was for.
    using Done = std::function<void(bool success)>;

    /// When one kind of data has to be fetched again.
    struct Due {
        bool fetched = false;         // false: right away
        uint32_t atMs = 0;
        [[nodiscard]] bool isDue(uint32_t nowMs) const;
        void in(uint32_t ms);
    };

    void refresh();
    /// Does what is due from _step on, one after the other: what comes next can depend on the answer before.
    void next();
    /// Whether this step has something to fetch now, which it then started.
    bool start(int step);
    Done finish(Due& due, uint32_t everyMs);

    void fetchSessions(size_t reach, Done done);
    void fetchMeeting(int key, Done done);
    void fetchForecast(const F1::Session& session, Done done);
    void fetchTrackWinner(const F1::Circuit& circuit, int meetingKey, Done done);
    void fetchStandings(const std::string& kind, int year, F1::Standings& standings, Done done);
    void fetchResult(int year, bool tryYearBefore, Done done);

    PeriodicJob _job;
    bool _enabled = false;
    F1::Season _season;
    int _step = 0;
    int64_t _nowMs = 0;               // of this run
    Due _sessionsDue, _meetingDue, _forecastDue, _winnerDue, _driversDue, _teamsDue, _resultDue;
};

#endif
