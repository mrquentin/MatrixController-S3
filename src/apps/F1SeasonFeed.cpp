#include "apps/F1SeasonFeed.h"

#include <Arduino.h>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include "SystemClock.h"
#include "apps/F1Look.h"
#include "net/HttpJson.h"

namespace {
    // TLS handshakes need a deep stack
    constexpr uint32_t SeasonTaskStackSize = 12 * 1024;
    // How often the task looks at what is due, not how often it asks for anything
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
        tm parts{};
        gmtime_r(&seconds, &parts);
        char text[24];
        strftime(text, sizeof(text), format, &parts);
        return text;
    }

    int yearOf(const int64_t ms) { return atoi(utc(ms, "%Y").c_str()); }
}

bool F1SeasonFeed::Due::isDue(const uint32_t nowMs) const {
    return !fetched || static_cast<int32_t>(nowMs - atMs) >= 0;
}

void F1SeasonFeed::Due::in(const uint32_t ms) {
    fetched = true;
    atMs = millis() + ms;
}

F1SeasonFeed::F1SeasonFeed() : _task("f1season", SeasonTaskStackSize, [this] { refresh(); }) {
    _task.setInterval(CheckIntervalMs);
}

void F1SeasonFeed::setEnabled(const bool enabled) {
    // Enabling a task runs it, so only do that once
    if (enabled == _enabled) return;
    _enabled = enabled;
    _task.setEnabled(enabled);
}

std::shared_ptr<const F1::Season> F1SeasonFeed::season() const {
    std::lock_guard lock(_mutex);
    return _season;
}

void F1SeasonFeed::publish(const F1::Season& season) {
    auto copy = std::make_shared<const F1::Season>(season);
    std::lock_guard lock(_mutex);
    _season = std::move(copy);
}

void F1SeasonFeed::refresh() {
    const int64_t nowMs = SystemClock::epochMs();
    // What comes next depends on the date
    _task.setInterval(nowMs == 0 ? WaitForClockMs : CheckIntervalMs);
    if (nowMs == 0) return;

    // Each part is published by itself: one that fails or takes long doesn't hold up the others
    F1::Season season = *this->season();
    const auto update = [&](Due& due, const uint32_t everyMs, const auto& fetch) {
        if (!due.isDue(millis())) return;
        const bool done = fetch();
        due.in(done ? everyMs : FailedMs);
        if (done) publish(season);
    };

    // Also when the last known session ends, however recently the list was fetched
    if (_sessionsDue.fetched && !season.sessions.empty() && !F1::nextSession(season, nowMs)) {
        season.sessions.clear();
        _sessionsDue = {};
    }
    update(_sessionsDue, SessionsEveryMs, [&] { return fetchSessions(nowMs, season); });

    if (const F1::Session* next = F1::nextSession(season, nowMs)) {
        if (next->meetingKey != season.meeting.key) {
            update(_meetingDue, 0, [&] { return fetchMeeting(next->meetingKey, season); });
        }
        if (season.forecast.sessionStartMs != 0 && season.forecast.sessionStartMs != next->startMs) {
            season.forecast = {};
            _forecastDue = {};
        }
        if (next->startMs - nowMs < ForecastReachMs) {
            update(_forecastDue, ForecastEveryMs, [&] { return fetchForecast(*next, season); });
        }
        const F1::Circuit* track = F1::nextTrack(season, nowMs);
        if (track && season.trackWinner.meetingKey != next->meetingKey) {
            update(_winnerDue, 0, [&] { return fetchTrackWinner(*track, next->meetingKey, season); });
        }
    }

    const int year = yearOf(nowMs);
    update(_driversDue, TablesEveryMs, [&] { return fetchStandings("driverstandings", year, season.drivers); });
    update(_teamsDue, TablesEveryMs, [&] { return fetchStandings("constructorstandings", year, season.teams); });
    update(_resultDue, TablesEveryMs, [&] { return fetchResult(year, season); });
}

bool F1SeasonFeed::fetchSessions(const int64_t nowMs, F1::Season& season) const {
    JsonDocument filter;
    F1::sessionsFilter(filter);
    // A race weekend is usually close. In the winter break the first ones are further away; asking for the
    // whole year right away would be a lot of data for one line on the panel
    for (const int days : {10, 45, 130}) {
        const int64_t untilMs = nowMs + int64_t{days} * 24 * 3600 * 1000;
        const std::string url = "https://api.openf1.org/v1/sessions?date_end>=" + utc(nowMs, "%Y-%m-%dT%H:%M:%S") +
                                "&date_end<=" + utc(untilMs, "%Y-%m-%dT%H:%M:%S");
        JsonDocument doc;
        const int status = fetchJson(url.c_str(), doc, &filter);
        // 404 is its answer for no sessions
        if (status != HTTP_CODE_OK && status != 404) return false;
        if (status == HTTP_CODE_OK && F1::parseSessions(doc.as<JsonArrayConst>(), season.sessions)) return true;
    }
    return false;
}

bool F1SeasonFeed::fetchMeeting(const int key, F1::Season& season) const {
    JsonDocument filter, doc;
    F1::meetingFilter(filter);
    const std::string url = "https://api.openf1.org/v1/meetings?meeting_key=" + std::to_string(key);
    return fetchJson(url.c_str(), doc, &filter) == HTTP_CODE_OK && F1::parseMeeting(doc.as<JsonArrayConst>(), season.meeting);
}

bool F1SeasonFeed::fetchForecast(const F1::Session& session, F1::Season& season) const {
    const F1::Circuit* circuit = F1::findCircuit(session.circuitKey);
    if (!circuit) return false;
    const std::string hour = utc(session.startMs, "%Y-%m-%dT%H:00");
    char url[256];
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&hourly=temperature_2m,precipitation_probability&timezone=GMT&start_hour=%s&end_hour=%s",
             circuit->latitude, circuit->longitude, hour.c_str(), hour.c_str());
    JsonDocument doc;
    if (fetchJson(url, doc) != HTTP_CODE_OK || !F1::parseForecast(doc.as<JsonObjectConst>(), season.forecast)) return false;
    season.forecast.sessionStartMs = session.startMs;
    return true;
}

bool F1SeasonFeed::fetchTrackWinner(const F1::Circuit& circuit, const int meetingKey, F1::Season& season) const {
    JsonDocument filter;
    F1::winnersFilter(filter);
    int total = 0;
    F1::TrackWinner winner;
    const auto fetch = [&](const int offset) {
        JsonDocument doc;
        const std::string url = std::string("https://api.jolpi.ca/ergast/f1/circuits/") + circuit.id +
                                "/results/1.json?limit=1&offset=" + std::to_string(offset);
        return fetchJson(url.c_str(), doc, &filter) == HTTP_CODE_OK && F1::parseWinners(doc.as<JsonObjectConst>(), total, winner);
    };
    // It lists the oldest first and can't turn that around, so the first answer only tells where the last one is
    if (!fetch(0) || (total > 1 && !fetch(total - 1))) return false;
    winner.meetingKey = meetingKey;
    season.trackWinner = std::move(winner);
    return true;
}

bool F1SeasonFeed::fetchStandings(const char* kind, const int year, F1::Standings& standings) const {
    JsonDocument filter;
    F1::standingsFilter(filter);
    const auto fetch = [&](const std::string& rounds, F1::Standings& into) {
        JsonDocument doc;
        const std::string url = "https://api.jolpi.ca/ergast/f1/" + rounds + "/" + kind + ".json";
        return fetchJson(url.c_str(), doc, &filter) == HTTP_CODE_OK && F1::parseStandings(doc.as<JsonObjectConst>(), into);
    };

    F1::Standings latest;
    // A new season has no standings before its first race
    if (!fetch(std::to_string(year), latest) && !fetch(std::to_string(year - 1), latest)) return false;
    F1::Standings before;
    // The arrows are only an extra: without the round before, nobody moved
    if (latest.round > 1 && fetch(std::to_string(latest.season) + "/" + std::to_string(latest.round - 1), before)) {
        F1::compareStandings(before, latest);
    }
    standings = std::move(latest);
    return true;
}

bool F1SeasonFeed::fetchResult(const int year, F1::Season& season) const {
    JsonDocument filter;
    F1::resultFilter(filter);
    for (const int each : {year, year - 1}) {
        JsonDocument doc;
        const std::string url = "https://api.jolpi.ca/ergast/f1/" + std::to_string(each) + "/last/results.json";
        const int status = fetchJson(url.c_str(), doc, &filter);
        // 404 is its answer for a season without a race so far
        if (status != HTTP_CODE_OK && status != 404) return false;
        if (status == HTTP_CODE_OK && F1::parseResult(doc.as<JsonObjectConst>(), season.lastRace)) return true;
    }
    return false;
}
