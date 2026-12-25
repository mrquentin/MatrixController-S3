#pragma once

#ifndef _F1SEASON_h
#define _F1SEASON_h

#include <cstdint>
#include <string>
#include <vector>
#include <ArduinoJson.h>
#include "apps/F1Look.h"

/// What the F1 app shows between sessions: the coming sessions (from OpenF1), the standings and the last
/// result (from Jolpica) and the weather at the track (from Open-Meteo). Only the data and its parsing, no
/// networking or drawing, so it can be tested off the board.
namespace F1 {
    struct Session {
        std::string name;             // short, e.g. "FP1" or "QUALIFYING"
        int64_t startMs = 0;          // since the epoch
        int64_t endMs = 0;
        int meetingKey = 0;
        int circuitKey = 0;
    };

    struct Meeting {
        int key = 0;                  // 0 while unknown
        std::string name;             // in capitals, e.g. "SAO PAULO GP"
        std::string country;          // e.g. "BRA"
    };

    struct Forecast {
        int64_t sessionStartMs = 0;   // the session it is for, 0 for none
        float temperature = 0;        // in °C
        int rainChance = 0;           // in %
    };

    /// Who won the latest race at the circuit of the next session.
    struct TrackWinner {
        int meetingKey = 0;           // the meeting it was looked up for, 0 while unknown
        std::string name;             // in capitals, empty for a circuit without a race so far
        int year = 0;
    };

    struct Standing {
        std::string id;               // driver code or team id, to find it in another table
        std::string name;             // in capitals
        std::string country;          // drivers only
        uint32_t teamColor = 0xFFFFFF;
        std::string points;
        float pointsValue = 0;
        int moved = 0;                // places gained since the round before, negative for lost
    };

    struct Standings {
        int season = 0;               // 0 while unknown
        int round = 0;
        std::vector<Standing> rows;   // in order
    };

    struct ResultRow {
        std::string code;
        std::string country;
        uint32_t teamColor = 0xFFFFFF;
        int gridPosition = 0;         // 0 for a start from the pit lane
        std::string gap;              // "WINNER", "+1.672", "+1 LAP" or "DNF"
        std::string points;
    };

    struct RaceResult {
        std::string race;             // in capitals, empty while unknown
        std::vector<ResultRow> rows;  // in order
    };

    struct Season {
        std::vector<Session> sessions;  // coming ones, soonest first; past ones may still be in it
        Meeting meeting;                // of the next session
        Forecast forecast;
        TrackWinner trackWinner;
        Standings drivers;
        Standings teams;
        RaceResult lastRace;
    };

    /// The first session that isn't over yet, or nullptr.
    const Session* nextSession(const Season& season, int64_t nowMs);

    /// The circuit of the next session, or nullptr if there is nothing to tell about it: it isn't known, its
    /// meeting isn't (yet), or that is testing instead of a Grand Prix.
    const Circuit* nextTrack(const Season& season, int64_t nowMs);

    /// "Practice 1" to "FP1", "Sprint Qualifying" to "SPRINT QUALI" and so on.
    std::string shortSessionName(const std::string& name);

    // Each comes with the filter that keeps only what is read, and leaves its result alone when it returns
    // false: there is nothing in the answer
    void sessionsFilter(JsonDocument& filter);
    bool parseSessions(JsonArrayConst answer, std::vector<Session>& sessions);

    void meetingFilter(JsonDocument& filter);
    bool parseMeeting(JsonArrayConst answer, Meeting& meeting);

    bool parseForecast(JsonObjectConst answer, Forecast& forecast);

    void winnersFilter(JsonDocument& filter);
    /// Winners at a circuit, oldest first: how many there are, and the last one of the answer.
    bool parseWinners(JsonObjectConst answer, int& total, TrackWinner& winner);

    void standingsFilter(JsonDocument& filter);
    /// Drivers' or teams' standings, whichever the answer has.
    bool parseStandings(JsonObjectConst answer, Standings& standings);
    /// Fills in how many places everyone moved since an earlier round.
    void compareStandings(const Standings& before, Standings& standings);

    void resultFilter(JsonDocument& filter);
    bool parseResult(JsonObjectConst answer, RaceResult& result);
}

#endif
