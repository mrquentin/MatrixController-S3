#pragma once

#ifndef _F1SEASONFEED_h
#define _F1SEASONFEED_h

#include <memory>
#include <mutex>
#include "apps/F1Season.h"
#include "apps/PeriodicTask.h"

/// Keeps F1::Season up to date in the background while enabled. None of its sources need an account.
class F1SeasonFeed {
public:
    F1SeasonFeed();

    void setEnabled(bool enabled);
    /// The latest data. Never null, and never changed once handed out.
    [[nodiscard]] std::shared_ptr<const F1::Season> season() const;

private:
    /// When one kind of data has to be fetched again.
    struct Due {
        bool fetched = false;         // false: right away
        uint32_t atMs = 0;
        [[nodiscard]] bool isDue(uint32_t nowMs) const;
        void in(uint32_t ms);
    };

    // Background task
    void refresh();
    bool fetchSessions(int64_t nowMs, F1::Season& season) const;
    bool fetchMeeting(int key, F1::Season& season) const;
    bool fetchForecast(const F1::Session& session, F1::Season& season) const;
    bool fetchTrackWinner(const F1::Circuit& circuit, int meetingKey, F1::Season& season) const;
    bool fetchStandings(const char* kind, int year, F1::Standings& standings) const;
    bool fetchResult(int year, F1::Season& season) const;
    void publish(const F1::Season& season);

    PeriodicTask _task;
    bool _enabled = false;

    mutable std::mutex _mutex;        // guards _season
    std::shared_ptr<const F1::Season> _season = std::make_shared<F1::Season>();

    // Only touched by the task
    Due _sessionsDue, _meetingDue, _forecastDue, _winnerDue, _driversDue, _teamsDue, _resultDue;
};

#endif
