#include "F1Season.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include "F1Look.h"
#include "F1Timing.h"

namespace F1 {
    namespace {
        int intOf(const Json& value, const int fallback = 0) { return static_cast<int>(value.integer(fallback)); }

        uint32_t teamColor(const std::string& id) {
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

    bool parseSessions(const Json& answer, std::vector<Session>& sessions) {
        std::vector<Session> found;
        for (const Json& entry : answer) {
            Session session;
            if (entry["is_cancelled"].boolean()) continue;
            // Both end in "+00:00", which parseIsoUtc() ignores
            if (!parseIsoUtc(entry["date_start"].text().c_str(), session.startMs)) continue;
            if (!parseIsoUtc(entry["date_end"].text().c_str(), session.endMs)) continue;
            session.name = shortSessionName(entry["session_name"].text());
            session.meetingKey = intOf(entry["meeting_key"]);
            session.circuitKey = intOf(entry["circuit_key"]);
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

    bool parseMeeting(const Json& answer, Meeting& meeting) {
        const Json entry = answer[size_t{0}];
        const int key = intOf(entry["meeting_key"]);
        if (key == 0) return false;
        meeting.key = key;
        meeting.name = plainCapitals(shortMeetingName(entry["meeting_name"].text()));
        meeting.country = entry["country_code"].text();
        return true;
    }

    bool parseForecast(const Json& answer, Forecast& forecast) {
        const float temperature = answer["hourly"]["temperature_2m"][size_t{0}].number(NAN);
        if (std::isnan(temperature)) return false;
        forecast.temperature = temperature;
        forecast.rainChance = intOf(answer["hourly"]["precipitation_probability"][size_t{0}]);
        return true;
    }

    void winnersFilter(JsonDocument& filter) {
        filter["MRData"]["total"] = true;
        JsonObject race = filter["MRData"]["RaceTable"]["Races"][0].to<JsonObject>();
        race["season"] = true;
        race["Results"][0]["Driver"]["familyName"] = true;
    }

    bool parseWinners(const Json& answer, int& total, TrackWinner& winner) {
        const Json data = answer["MRData"];
        const int count = intOf(data["total"], -1);
        if (count < 0) return false;
        total = count;
        Json race;
        for (const Json& each : data["RaceTable"]["Races"]) race = each;
        if (race.isNull()) return total == 0;
        winner.name = plainCapitals(race["Results"][size_t{0}]["Driver"]["familyName"].text());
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

    bool parseStandings(const Json& answer, Standings& standings) {
        const Json list = answer["MRData"]["StandingsTable"]["StandingsLists"][size_t{0}];
        Standings found;
        found.season = intOf(list["season"]);
        found.round = intOf(list["round"]);

        const auto add = [&found](Standing row, const Json& entry) {
            row.points = entry["points"].text("0");
            row.pointsValue = strtof(row.points.c_str(), nullptr);
            found.rows.push_back(std::move(row));
        };
        for (const Json& entry : list["DriverStandings"]) {
            Standing row;
            row.id = entry["Driver"]["driverId"].text();
            row.name = plainCapitals(entry["Driver"]["familyName"].text());
            row.country = countryOfNationality(entry["Driver"]["nationality"].text());
            // Someone who changed teams is listed with all of them, the latest last
            for (const Json& team : entry["Constructors"]) row.teamColor = teamColor(team["constructorId"].text());
            add(std::move(row), entry);
        }
        for (const Json& entry : list["ConstructorStandings"]) {
            Standing row;
            row.id = entry["Constructor"]["constructorId"].text();
            const Team* team = findTeam(row.id);
            row.name = team ? team->name : withoutEnd(plainCapitals(entry["Constructor"]["name"].text()), " F1 TEAM");
            row.teamColor = teamColor(row.id);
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

    bool parseResult(const Json& answer, RaceResult& result) {
        const Json race = answer["MRData"]["RaceTable"]["Races"][size_t{0}];
        RaceResult found;
        found.race = plainCapitals(shortMeetingName(race["raceName"].text()));
        int winnerLaps = 0;
        for (const Json& entry : race["Results"]) {
            ResultRow row;
            const std::string name = plainCapitals(entry["Driver"]["familyName"].text());
            row.code = entry["Driver"]["code"].text(name.substr(0, 3).c_str());
            row.country = countryOfNationality(entry["Driver"]["nationality"].text());
            row.teamColor = teamColor(entry["Constructor"]["constructorId"].text());
            row.gridPosition = intOf(entry["grid"]);
            row.points = entry["points"].text("0");

            const int laps = intOf(entry["laps"]);
            const std::string position = entry["positionText"].text();
            const char first = position.empty() ? '\0' : position[0];
            if (found.rows.empty()) {
                winnerLaps = laps;
                row.gap = "WINNER";
            } else if (first < '0' || first > '9') {
                row.gap = first == 'D' || first == 'E' ? "DSQ" : first == 'W' ? "DNS" : "DNF";
            } else if (laps < winnerLaps) {
                // The time that comes with it is to whoever was that many laps down first
                row.gap = "+" + std::to_string(winnerLaps - laps) + (winnerLaps - laps == 1 ? " LAP" : " LAPS");
            } else {
                row.gap = entry["Time"]["time"].text();
            }
            found.rows.push_back(std::move(row));
        }
        if (found.rows.empty()) return false;
        result = std::move(found);
        return true;
    }
}
