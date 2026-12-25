#include "F1SeasonData.h"

#include <emscripten.h>
#include <cstdlib>
#include <ctime>
#include "SystemClock.h"

// The server's own answer, or "" to use the samples: {"status": 200, "body": "..."}
EM_JS_DEPS(seasonReply, "$stringToNewUTF8,$UTF8ToString");
EM_JS(char*, seasonReply, (const char* url), {
    return stringToNewUTF8(Module.seasonReply ? Module.seasonReply(UTF8ToString(url)) : "");
});

namespace {
    // Made-up drivers, in real teams for their colours: name, nationality, team, points, points before the
    // last round, and in the last race the place on the grid and the gap
    struct Entry {
        const char* code; const char* name; const char* nationality; const char* team;
        int points; int before; int grid; const char* gap;
    };
    constexpr Entry entries[] = {
        {"ALF", "Alfa", "Italian", "mclaren", 180, 155, 5, "1:27:36.635"},
        {"BRV", "Bravo", "Dutch", "williams", 154, 142, 1, "+1.672"},
        {"CHA", "Charlie", "British", "ferrari", 151, 133, 2, "+4.006"},
        {"DEL", "Delta", "Monegasque", "aston_martin", 120, 135, 3, "+10.707"},
        {"ECH", "Échö", "Spanish", "mercedes", 98, 88, 8, "+11.778"},
        {"FOX", "Foxtrot", "French", "alpine", 76, 68, 4, "+1:14.443"},
        {"GOL", "Golf", "Brazilian", "audi", 60, 54, 11, "+1:23.174"},
        {"HOT", "Hotel", "Canadian", "haas", 41, 37, 7, nullptr},
        {"IND", "India", "Australian", "rb", 22, 20, 0, nullptr},
        {"JUL", "Juliett-Kilo", "Japanese", "red_bull", 9, 8, 10, nullptr},
        {"LIM", "Lima", "Mexican", "cadillac", 0, 0, 9, nullptr},
    };
    constexpr int DayMs = 24 * 3600 * 1000;

    std::string isoUtc(const int64_t ms) {
        const time_t seconds = ms / 1000;
        char text[32];
        strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%S+00:00", gmtime(&seconds));
        return text;
    }

    /// The next weekend starts four days from today at 17:30 UTC.
    void writeSessions(JsonArray sessions) {
        struct Slot { const char* name; int day, minute, minutes; };
        constexpr Slot slots[] = {{"Practice 1", 4, 17 * 60 + 30, 60}, {"Practice 2", 4, 21 * 60, 60},
                                  {"Practice 3", 5, 16 * 60 + 30, 60}, {"Qualifying", 5, 20 * 60, 60},
                                  {"Race", 6, 18 * 60, 120}};
        static const int64_t today = SystemClock::epochMs() / DayMs * DayMs;
        for (const Slot& slot : slots) {
            const int64_t start = today + int64_t{slot.day} * DayMs + slot.minute * 60000;
            if (start + slot.minutes * 60000 < SystemClock::epochMs()) continue;
            auto session = sessions.add<JsonObject>();
            session["session_name"] = slot.name;
            session["date_start"] = isoUtc(start);
            session["date_end"] = isoUtc(start + slot.minutes * 60000);
            session["meeting_key"] = 1;
            session["circuit_key"] = 14;
        }
    }

    void writeStandings(JsonObject table, const bool teams, const bool before) {
        auto list = table["StandingsLists"][0].to<JsonObject>();
        list["season"] = "2026";
        list["round"] = before ? "6" : "7";
        // Before the last round, Delta was third
        int order[std::size(entries)];
        for (size_t i = 0; i < std::size(entries); ++i) order[i] = static_cast<int>(i);
        if (before) std::swap(order[2], order[3]);
        for (const int index : order) {
            const Entry& entry = entries[index];
            auto row = list[teams ? "ConstructorStandings" : "DriverStandings"].add<JsonObject>();
            row["points"] = std::to_string(before ? entry.before : entry.points);
            if (teams) {
                row["Constructor"]["constructorId"] = entry.team;
                continue;
            }
            row["Driver"]["driverId"] = entry.code;
            row["Driver"]["familyName"] = entry.name;
            row["Driver"]["nationality"] = entry.nationality;
            row["Constructors"][0]["constructorId"] = entry.team;
        }
    }

    void writeResult(JsonObject race) {
        race["raceName"] = "Monaco Grand Prix";
        for (size_t i = 0; i < std::size(entries); ++i) {
            const Entry& entry = entries[i];
            const bool retired = i + 1 == std::size(entries);
            auto row = race["Results"].add<JsonObject>();
            row["positionText"] = retired ? "R" : std::to_string(i + 1);
            row["grid"] = std::to_string(entry.grid);
            row["laps"] = std::to_string(entry.gap ? 78 : retired ? 12 : i < 9 ? 77 : 76);
            constexpr int points[] = {25, 18, 15, 12, 10, 8, 6, 4, 2, 1, 0};
            row["points"] = std::to_string(points[i]);
            row["Driver"]["code"] = entry.code;
            row["Driver"]["nationality"] = entry.nationality;
            row["Constructor"]["constructorId"] = entry.team;
            if (entry.gap) row["Time"]["time"] = entry.gap;
        }
    }

    bool has(const String& url, const char* part) { return url.find(part) != String::npos; }
}

bool isSeasonRequest(const String& url) {
    return has(url, "api.openf1.org") || has(url, "api.jolpi.ca") || has(url, "precipitation_probability");
}

int seasonResponse(const String& url, JsonDocument& doc, const JsonDocument* filter) {
    std::string reply;
    int status = HTTP_CODE_OK;
    char* text = seasonReply(url.c_str());
    if (*text) {
        JsonDocument answer;
        deserializeJson(answer, text);
        status = answer["status"];
        reply = answer["body"] | "";
    }
    free(text);

    if (status != HTTP_CODE_OK) return status;
    if (reply.empty()) {
        JsonDocument sample;
        if (has(url, "/sessions?")) {
            writeSessions(sample.to<JsonArray>());
            if (sample.size() == 0) return 404;
        } else if (has(url, "/meetings?")) {
            sample[0]["meeting_key"] = 1;
            sample[0]["meeting_name"] = "São Paulo Grand Prix";
            sample[0]["country_code"] = "BRA";
        } else if (has(url, "standings.json")) {
            writeStandings(sample["MRData"]["StandingsTable"].to<JsonObject>(), has(url, "constructor"), has(url, "/6/"));
        } else if (has(url, "/circuits/")) {
            // The first of two winners there, then the last
            const bool last = has(url, "offset=1");
            sample["MRData"]["total"] = "2";
            JsonObject race = sample["MRData"]["RaceTable"]["Races"][0].to<JsonObject>();
            race["season"] = last ? "2025" : "1973";
            race["Results"][0]["Driver"]["familyName"] = entries[last ? 1 : 0].name;
        } else if (has(url, "results.json")) {
            writeResult(sample["MRData"]["RaceTable"]["Races"][0].to<JsonObject>());
        } else {
            sample["hourly"]["temperature_2m"][0] = 25.4;
            sample["hourly"]["precipitation_probability"][0] = 10;
        }
        serializeJson(sample, reply);
    }
    const auto error = filter ? deserializeJson(doc, reply, DeserializationOption::Filter(*filter)) : deserializeJson(doc, reply);
    return error ? HttpInvalidJson : HTTP_CODE_OK;
}
