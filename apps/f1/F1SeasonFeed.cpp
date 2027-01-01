#include "F1SeasonFeed.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <iterator>
#include <utility>
#include "F1Look.h"
#include "matrix/Clock.h"

namespace {
    // How often it looks at what is due, not how often it asks for anything
    constexpr uint32_t CheckIntervalMs = 60 * 1000;
    constexpr uint32_t WaitForClockMs = 2000;

    constexpr uint32_t MinuteMs = 60 * 1000;
    constexpr uint32_t FailedMs = 2 * MinuteMs;
    constexpr uint32_t SessionsEveryMs = 6 * 60 * MinuteMs;
    constexpr uint32_t ForecastEveryMs = 60 * MinuteMs;
    constexpr uint32_t TablesEveryMs = 30 * MinuteMs;
    // Open-Meteo has no forecast further ahead
    constexpr int64_t ForecastReachMs = int64_t{14} * 24 * 60 * MinuteMs;

    std::string utc(const int64_t ms, const char* format) {
        const auto seconds = static_cast<time_t>(ms / 1000);
        char text[24];
        strftime(text, sizeof(text), format, gmtime(&seconds));
        return text;
    }

    int yearOf(const int64_t ms) { return atoi(utc(ms, "%Y").c_str()); }

    // 404 is how both OpenF1 and Jolpica say that there is nothing
    constexpr int NothingFound = 404;

    // A race weekend is usually close. In the winter break the first ones are further away; asking for the
    // whole year right away would be a lot of data for one line on the panel
    constexpr int SessionDays[] = {10, 45, 130};
    constexpr const char* Jolpica = "https://api.jolpi.ca/ergast/f1/";

    using WriteFilter = void (*)(JsonDocument&);
    void get(const std::string& url, const WriteFilter writeFilter, Http::Done done) {
        JsonDocument filter;
        writeFilter(filter);
        Http::getJson(url, std::move(done), &filter);
    }
}

bool F1SeasonFeed::Due::isDue(const uint32_t nowMs) const {
    return !fetched || static_cast<int32_t>(nowMs - atMs) >= 0;
}

void F1SeasonFeed::Due::in(const uint32_t ms) {
    fetched = true;
    atMs = Clock::millis() + ms;
}

F1SeasonFeed::F1SeasonFeed() : _job([this] { refresh(); }) {
    _job.setInterval(CheckIntervalMs);
}

void F1SeasonFeed::setEnabled(const bool enabled) {
    // Enabling a job runs it, so only do that once
    if (enabled == _enabled) return;
    _enabled = enabled;
    _job.setEnabled(enabled);
}

void F1SeasonFeed::refresh() {
    _nowMs = Clock::epochMs();
    // What comes next depends on the date
    _job.setInterval(_nowMs == 0 ? WaitForClockMs : CheckIntervalMs);
    if (_nowMs == 0) {
        _job.done();
        return;
    }
    // Also when the last known session ends, however recently the list was fetched
    if (_sessionsDue.fetched && !_season.sessions.empty() && !F1::nextSession(_season, _nowMs)) {
        _season.sessions.clear();
        _sessionsDue = {};
    }
    _step = 0;
    next();
}

void F1SeasonFeed::next() {
    constexpr int Steps = 7;
    // Each part is shown as soon as it's there: one that fails or takes long doesn't hold up the others.
    // A run that began goes on when this is disabled, so the data is there when a session ends early
    while (_step < Steps) {
        if (start(_step++)) return;
    }
    _job.done();
}

F1SeasonFeed::Done F1SeasonFeed::finish(Due& due, const uint32_t everyMs) {
    return [this, &due, everyMs](const bool success) {
        due.in(success ? everyMs : FailedMs);
        next();
    };
}

bool F1SeasonFeed::start(const int step) {
    Due* const dues[] = {&_sessionsDue, &_meetingDue, &_forecastDue, &_winnerDue, &_driversDue, &_teamsDue, &_resultDue};
    Due& due = *dues[step];
    const F1::Session* coming = F1::nextSession(_season, _nowMs);
    if (step == 2 && coming && _season.forecast.sessionStartMs != 0 && _season.forecast.sessionStartMs != coming->startMs) {
        _season.forecast = {};
        _forecastDue = {};
    }
    if (!due.isDue(Clock::millis())) return false;

    const int year = yearOf(_nowMs);
    switch (step) {
        case 0:
            fetchSessions(0, finish(due, SessionsEveryMs));
            return true;
        case 1:
            if (!coming || coming->meetingKey == _season.meeting.key) return false;
            fetchMeeting(coming->meetingKey, finish(due, 0));
            return true;
        case 2:
            if (!coming || coming->startMs - _nowMs >= ForecastReachMs) return false;
            fetchForecast(*coming, finish(due, ForecastEveryMs));
            return true;
        case 3: {
            const F1::Circuit* track = F1::nextTrack(_season, _nowMs);
            if (!track || _season.trackWinner.meetingKey == coming->meetingKey) return false;
            fetchTrackWinner(*track, coming->meetingKey, finish(due, 0));
            return true;
        }
        case 4:
            fetchStandings("driverstandings", year, _season.drivers, finish(due, TablesEveryMs));
            return true;
        case 5:
            fetchStandings("constructorstandings", year, _season.teams, finish(due, TablesEveryMs));
            return true;
        default:
            fetchResult(year, true, finish(due, TablesEveryMs));
            return true;
    }
}

void F1SeasonFeed::fetchSessions(const size_t reach, Done done) {
    const int64_t untilMs = _nowMs + int64_t{SessionDays[reach]} * 24 * 3600 * 1000;
    const std::string url = "https://api.openf1.org/v1/sessions?date_end>=" + utc(_nowMs, "%Y-%m-%dT%H:%M:%S") +
                            "&date_end<=" + utc(untilMs, "%Y-%m-%dT%H:%M:%S");
    get(url, F1::sessionsFilter, [this, reach, done = std::move(done)](const int status, const Json& answer) {
        if (status != Http::Ok && status != NothingFound) return done(false);
        if (status == Http::Ok && F1::parseSessions(answer, _season.sessions)) return done(true);
        if (reach + 1 == std::size(SessionDays)) return done(false);
        fetchSessions(reach + 1, done);
    });
}

void F1SeasonFeed::fetchMeeting(const int key, Done done) {
    get("https://api.openf1.org/v1/meetings?meeting_key=" + std::to_string(key), F1::meetingFilter,
        [this, done = std::move(done)](const int status, const Json& answer) {
            done(status == Http::Ok && F1::parseMeeting(answer, _season.meeting));
        });
}

void F1SeasonFeed::fetchForecast(const F1::Session& session, Done done) {
    const F1::Circuit* circuit = F1::findCircuit(session.circuitKey);
    if (!circuit) return done(false);
    const std::string hour = utc(session.startMs, "%Y-%m-%dT%H:00");
    char url[256];
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&hourly=temperature_2m,precipitation_probability&timezone=GMT&start_hour=%s&end_hour=%s",
             circuit->latitude, circuit->longitude, hour.c_str(), hour.c_str());
    Http::getJson(url, [this, startMs = session.startMs, done = std::move(done)](const int status, const Json& answer) {
        const bool success = status == Http::Ok && F1::parseForecast(answer, _season.forecast);
        if (success) _season.forecast.sessionStartMs = startMs;
        done(success);
    });
}

void F1SeasonFeed::fetchTrackWinner(const F1::Circuit& circuit, const int meetingKey, Done done) {
    const std::string url = std::string(Jolpica) + "circuits/" + circuit.id + "/results/1.json?limit=1&offset=";
    const auto keep = [this, meetingKey](F1::TrackWinner winner) {
        winner.meetingKey = meetingKey;
        _season.trackWinner = std::move(winner);
    };
    // It lists the oldest first and can't turn that around, so the first answer only tells where the last one is
    get(url + "0", F1::winnersFilter, [url, keep, done = std::move(done)](const int status, const Json& answer) {
        int total = 0;
        F1::TrackWinner winner;
        if (status != Http::Ok || !F1::parseWinners(answer, total, winner)) return done(false);
        if (total <= 1) {
            keep(std::move(winner));
            return done(true);
        }
        get(url + std::to_string(total - 1), F1::winnersFilter, [keep, done](const int lastStatus, const Json& last) {
            int count = 0;
            F1::TrackWinner latest;
            const bool success = lastStatus == Http::Ok && F1::parseWinners(last, count, latest);
            if (success) keep(std::move(latest));
            done(success);
        });
    });
}

void F1SeasonFeed::fetchStandings(const std::string& kind, const int year, F1::Standings& standings, Done done) {
    const auto urlOf = [kind](const std::string& rounds) { return Jolpica + rounds + "/" + kind + ".json"; };
    const auto compare = [urlOf, &standings, done](F1::Standings latest) {
        if (latest.round <= 1) {
            standings = std::move(latest);
            return done(true);
        }
        const std::string before = std::to_string(latest.season) + "/" + std::to_string(latest.round - 1);
        get(urlOf(before), F1::standingsFilter,
            [&standings, done, latest = std::move(latest)](const int status, const Json& answer) mutable {
                // The arrows are only an extra: without the round before, nobody moved
                F1::Standings earlier;
                if (status == Http::Ok && F1::parseStandings(answer, earlier)) F1::compareStandings(earlier, latest);
                standings = std::move(latest);
                done(true);
            });
    };
    get(urlOf(std::to_string(year)), F1::standingsFilter, [=](const int status, const Json& answer) {
        F1::Standings latest;
        if (status == Http::Ok && F1::parseStandings(answer, latest)) return compare(std::move(latest));
        // A new season has no standings before its first race
        get(urlOf(std::to_string(year - 1)), F1::standingsFilter, [=](const int beforeStatus, const Json& before) {
            F1::Standings last;
            if (beforeStatus != Http::Ok || !F1::parseStandings(before, last)) return done(false);
            compare(std::move(last));
        });
    });
}

void F1SeasonFeed::fetchResult(const int year, const bool tryYearBefore, Done done) {
    get(Jolpica + std::to_string(year) + "/last/results.json", F1::resultFilter,
        [this, year, tryYearBefore, done = std::move(done)](const int status, const Json& answer) {
            if (status != Http::Ok && status != NothingFound) return done(false);
            if (status == Http::Ok && F1::parseResult(answer, _season.lastRace)) return done(true);
            // A season without a race so far
            if (!tryYearBefore) return done(false);
            fetchResult(year - 1, false, done);
        });
}
