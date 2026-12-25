#include "apps/F1Season.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include "apps/F1Look.h"
#include "apps/F1Timing.h"

namespace F1 {
    namespace {
        /// Jolpica gives every number as text.
        int intOf(const JsonVariantConst value) {
            const char* text = value | "";
            return atoi(text);
        }

        uint32_t teamColor(const char* id) {
            const Team* team = findTeam(id);
            return team ? team->color : 0xFFFFFF;
        }

        std::string withoutEnd(std::string text, const char* end) {
            const size_t length = strlen(end);
            if (text.size() > length && text.compare(text.size() - length, length, end) == 0) text.resize(text.size() - length);
            return text;
        }
    }

    const Session* nextSession(const Season& season, const int64_t nowMs) {
        for (const Session& session : season.sessions) if (session.endMs > nowMs) return &session;
        return nullptr;
    }

    const Circuit* nextTrack(const Season& season, const int64_t nowMs) {
        const Session* next = nextSession(season, nowMs);
        if (!next || season.meeting.key != next->meetingKey) return nullptr;
        if (season.meeting.name.find("TESTING") != std::string::npos) return nullptr;
        return findCircuit(next->circuitKey);
    }

    std::string shortSessionName(const std::string& name) {
        if (name.rfind("Practice ", 0) == 0) return "FP" + name.substr(strlen("Practice "));
        if (name == "Sprint Qualifying" || name == "Sprint Shootout") return "SPRINT QUALI";
        return plainCapitals(name);
    }

    void sessionsFilter(JsonDocument& filter) {
        for (const char* field : {"session_name", "date_start", "date_end", "meeting_key", "circuit_key", "is_cancelled"}) {
            filter[0][field] = true;
        }
    }

    bool parseSessions(const JsonArrayConst answer, std::vector<Session>& sessions) {
        std::vector<Session> found;
        for (const JsonObjectConst entry : answer) {
            Session session;
            if (entry["is_cancelled"] | false) continue;
            // Both end in "+00:00", which parseIsoUtc() ignores
            if (!parseIsoUtc(entry["date_start"] | "", session.startMs)) continue;
            if (!parseIsoUtc(entry["date_end"] | "", session.endMs)) continue;
            session.name = shortSessionName(entry["session_name"] | "");
            session.meetingKey = entry["meeting_key"] | 0;
            session.circuitKey = entry["circuit_key"] | 0;
            found.push_back(std::move(session));
        }
        if (found.empty()) return false;
        std::sort(found.begin(), found.end(), [](const Session& a, const Session& b) { return a.startMs < b.startMs; });
        sessions = std::move(found);
        return true;
    }

    void meetingFilter(JsonDocument& filter) {
        for (const char* field : {"meeting_key", "meeting_name", "country_code"}) filter[0][field] = true;
    }

    bool parseMeeting(const JsonArrayConst answer, Meeting& meeting) {
        const JsonObjectConst entry = answer[0];
        const int key = entry["meeting_key"] | 0;
        if (key == 0) return false;
        meeting.key = key;
        meeting.name = plainCapitals(shortMeetingName(entry["meeting_name"] | ""));
        meeting.country = entry["country_code"] | "";
        return true;
    }

    bool parseForecast(const JsonObjectConst answer, Forecast& forecast) {
        const JsonVariantConst temperature = answer["hourly"]["temperature_2m"][0];
        if (!temperature.is<float>()) return false;
        forecast.temperature = temperature;
        forecast.rainChance = answer["hourly"]["precipitation_probability"][0] | 0;
        return true;
    }

    void winnersFilter(JsonDocument& filter) {
        filter["MRData"]["total"] = true;
        JsonObject race = filter["MRData"]["RaceTable"]["Races"][0].to<JsonObject>();
        race["season"] = true;
        race["Results"][0]["Driver"]["familyName"] = true;
    }

    bool parseWinners(const JsonObjectConst answer, int& total, TrackWinner& winner) {
        const JsonObjectConst data = answer["MRData"];
        if (!data["total"].is<const char*>()) return false;
        total = intOf(data["total"]);
        const JsonArrayConst races = data["RaceTable"]["Races"];
        if (races.size() == 0) return total == 0;
        const JsonObjectConst race = races[races.size() - 1];
        winner.name = plainCapitals(race["Results"][0]["Driver"]["familyName"] | "");
        winner.year = intOf(race["season"]);
        return true;
    }

    void standingsFilter(JsonDocument& filter) {
        JsonObject list = filter["MRData"]["StandingsTable"]["StandingsLists"][0].to<JsonObject>();
        list["season"] = true;
        list["round"] = true;
        for (const char* kind : {"DriverStandings", "ConstructorStandings"}) list[kind][0]["points"] = true;
        JsonObject driver = list["DriverStandings"][0]["Driver"].to<JsonObject>();
        for (const char* field : {"driverId", "familyName", "nationality"}) driver[field] = true;
        list["DriverStandings"][0]["Constructors"][0]["constructorId"] = true;
        list["ConstructorStandings"][0]["Constructor"]["constructorId"] = true;
        list["ConstructorStandings"][0]["Constructor"]["name"] = true;
    }

    bool parseStandings(const JsonObjectConst answer, Standings& standings) {
        const JsonObjectConst list = answer["MRData"]["StandingsTable"]["StandingsLists"][0];
        Standings found;
        found.season = intOf(list["season"]);
        found.round = intOf(list["round"]);

        const auto add = [&found](Standing row, const JsonObjectConst entry) {
            row.points = entry["points"] | "0";
            row.pointsValue = strtof(row.points.c_str(), nullptr);
            found.rows.push_back(std::move(row));
        };
        for (const JsonObjectConst entry : list["DriverStandings"].as<JsonArrayConst>()) {
            Standing row;
            row.id = entry["Driver"]["driverId"] | "";
            row.name = plainCapitals(entry["Driver"]["familyName"] | "");
            row.country = countryOfNationality(entry["Driver"]["nationality"] | "");
            // Someone who changed teams is listed with all of them, the latest last
            const JsonArrayConst teams = entry["Constructors"];
            if (teams.size() > 0) row.teamColor = teamColor(teams[teams.size() - 1]["constructorId"] | "");
            add(std::move(row), entry);
        }
        for (const JsonObjectConst entry : list["ConstructorStandings"].as<JsonArrayConst>()) {
            Standing row;
            row.id = entry["Constructor"]["constructorId"] | "";
            const Team* team = findTeam(row.id);
            row.name = team ? team->name : withoutEnd(plainCapitals(entry["Constructor"]["name"] | ""), " F1 TEAM");
            row.teamColor = teamColor(row.id.c_str());
            add(std::move(row), entry);
        }
        if (found.rows.empty()) return false;
        standings = std::move(found);
        return true;
    }

    void compareStandings(const Standings& before, Standings& standings) {
        for (size_t i = 0; i < standings.rows.size(); ++i) {
            Standing& row = standings.rows[i];
            const auto was = std::find_if(before.rows.begin(), before.rows.end(),
                                          [&row](const Standing& other) { return other.id == row.id; });
            row.moved = was == before.rows.end() ? 0 : static_cast<int>(was - before.rows.begin()) - static_cast<int>(i);
        }
    }

    void resultFilter(JsonDocument& filter) {
        JsonObject race = filter["MRData"]["RaceTable"]["Races"][0].to<JsonObject>();
        race["raceName"] = true;
        JsonObject row = race["Results"][0].to<JsonObject>();
        for (const char* field : {"positionText", "grid", "laps", "points"}) row[field] = true;
        for (const char* field : {"code", "familyName", "nationality"}) row["Driver"][field] = true;
        row["Constructor"]["constructorId"] = true;
        row["Time"]["time"] = true;
    }

    bool parseResult(const JsonObjectConst answer, RaceResult& result) {
        const JsonObjectConst race = answer["MRData"]["RaceTable"]["Races"][0];
        RaceResult found;
        found.race = plainCapitals(shortMeetingName(race["raceName"] | ""));
        int winnerLaps = 0;
        for (const JsonObjectConst entry : race["Results"].as<JsonArrayConst>()) {
            ResultRow row;
            const std::string name = plainCapitals(entry["Driver"]["familyName"] | "");
            row.code = entry["Driver"]["code"] | name.substr(0, 3).c_str();
            row.country = countryOfNationality(entry["Driver"]["nationality"] | "");
            row.teamColor = teamColor(entry["Constructor"]["constructorId"] | "");
            row.gridPosition = intOf(entry["grid"]);
            row.points = entry["points"] | "0";

            const int laps = intOf(entry["laps"]);
            const char* position = entry["positionText"] | "";
            if (found.rows.empty()) {
                winnerLaps = laps;
                row.gap = "WINNER";
            } else if (*position < '0' || *position > '9') {
                row.gap = *position == 'D' || *position == 'E' ? "DSQ" : *position == 'W' ? "DNS" : "DNF";
            } else if (laps < winnerLaps) {
                // The time that comes with it is to whoever was that many laps down first
                row.gap = "+" + std::to_string(winnerLaps - laps) + (winnerLaps - laps == 1 ? " LAP" : " LAPS");
            } else {
                row.gap = entry["Time"]["time"] | "";
            }
            found.rows.push_back(std::move(row));
        }
        if (found.rows.empty()) return false;
        result = std::move(found);
        return true;
    }
}
