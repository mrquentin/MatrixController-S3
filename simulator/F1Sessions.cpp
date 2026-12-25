#include "F1Sessions.h"

#include <emscripten.h>
#include <algorithm>
#include <cstdlib>
#include <ctime>
#include "SystemClock.h"
#include "Tasks.h"

// A recorded reply for this simulated time. It stays in JS because recordings can be large.
EM_JS_DEPS(recordedReply, "$stringToNewUTF8");
EM_JS(char*, recordedReply, (double epoch), { return stringToNewUTF8(Module.recordedReply(epoch)); });

namespace {
    // Same order as the lists in F1Sessions.svelte
    enum class State { NotStarted, Running, Suspended, PlayerPaused, Finished, Closed, NoSession };

    struct Session {
        const char* type;
        const char* name;
        int part;      // Q1-Q3
        int laps;
        int minutes;   // on the session clock, 0 without one
    };

    constexpr Session sessions[] = {
        {"Race", "Race", 0, 70, 0},
        {"Race", "Sprint", 0, 24, 0},
        {"Practice", "Practice 2", 0, 0, 60},
        {"Qualifying", "Qualifying", 1, 0, 18},
        {"Qualifying", "Qualifying", 2, 0, 15},
        {"Qualifying", "Qualifying", 3, 0, 12},
        {"Qualifying", "Sprint Qualifying", 1, 0, 12},
        {"Qualifying", "Sprint Qualifying", 2, 0, 10},
        {"Qualifying", "Sprint Qualifying", 3, 0, 8},
        {"Practice", "Day 1", 0, 0, 240},  // testing
    };

    // Made-up drivers and times: position, code, team colour, best lap in each qualifying part. Then for races
    // the place on the grid, the gap to the car ahead, the tyre and the lap it was fitted on
    struct Car {
        const char* number; int position; const char* code; const char* name; const char* country; const char* colour;
        const char* laps[3]; const char* grid; int gapMs; const char* tyre; int tyreSince;
    };
    constexpr Car cars[] = {
        {"101", 2, "BRV", "Bravo", "NED", "00A0DE", {"1:13.402", "1:12.913", "1:12.377"}, "1", 2155, "MEDIUM", 0},
        {"102", 1, "ALF", "Alfa", "ITA", "F58020", {"1:13.127", "1:12.688", "1:12.105"}, "5", 0, "SOFT", 0},
        {"103", 4, "DEL", "Delta", "MON", "229971", {"1:14.006", "1:13.350", ""}, "3", 2435, "HARD", 0},
        {"104", 3, "CHA", "Charlie", "GBR", "E8002D", {"1:13.815", "1:13.054", ""}, "2", 1247, "SOFT", 0},
        {"105", 5, "ECH", "Echo", "ESP", "27F4D2", {"1:14.251", "1:13.610", ""}, "8", 15423, "MEDIUM", -4},
        {"106", 6, "FOX", "Foxtrot", "FRA", "00A1E8", {"1:14.377", "", ""}, "4", 3010, "INTERMEDIATE", 0},
        {"107", 7, "GOL", "Golf", "BRA", "F50537", {"1:14.590", "", ""}, "11", 4120, "WET", 0},
        {"108", 8, "HOT", "Hotel", "CAN", "DEE1E2", {"1:14.733", "", ""}, "7", 1980, "MEDIUM", 0},
        {"109", 9, "IND", "India", "AUS", "6692FF", {"1:15.002", "", ""}, "", 2204, "HARD", 0},
        {"110", 10, "JUL", "Juliett", "JPN", "3671FF", {"1:15.118", "", ""}, "10", -1, "HARD", 0},
        {"111", 11, "LIM", "Lima", "", "AAAAAD", {"", "", ""}, "9", -1, "UNKNOWN", 0},
    };
    // What happens in a race, in ms of running: 2 passes 1, then 4 catches up with 3 and stays there
    constexpr uint32_t PassMs = 50000;
    constexpr uint32_t CatchUpMs = 60000;

    const Session* session = &sessions[0];
    State state = State::Running;
    bool recording;  // the sample session waits meanwhile

    // Time left at `since` on the simulated clock. Like MultiViewer, the samples only send a new
    // pair when the clock starts or stops, the firmware counts down in between.
    int64_t remaining, since;

    int64_t timeLeft() {
        if (state != State::Running || recording) return remaining;
        return std::max<int64_t>(0, remaining - (SystemClock::epochMs() - since));
    }

    // The laps only count while the session runs: how long it did until startedMs
    uint32_t ranMs, startedMs;

    uint32_t runningMs() {
        return state == State::Running && !recording ? ranMs + (millis() - startedMs) : ranMs;
    }

    std::string isoUtc(const int64_t ms) {
        const time_t seconds = ms / 1000;
        char text[32];
        strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%S", gmtime(&seconds));
        char fraction[8];
        snprintf(fraction, sizeof(fraction), ".%03dZ", static_cast<int>(ms % 1000));
        return std::string(text) + fraction;
    }

    std::string duration(const int64_t ms) {
        char text[24];
        snprintf(text, sizeof(text), "%02d:%02d:%02d.%03d", static_cast<int>(ms / 3600000),
                 static_cast<int>(ms / 60000 % 60), static_cast<int>(ms / 1000 % 60), static_cast<int>(ms % 1000));
        return text;
    }

    const char* sessionStatus() {
        switch (state) {
            case State::NotStarted: return "Inactive";
            case State::Suspended: return "Aborted";
            case State::Finished: return "Finished";
            case State::Closed: return "Ends";
            default: return session->minutes && timeLeft() == 0 ? "Finished" : "Started";
        }
    }

    std::string seconds(const int ms) {
        char text[16];
        snprintf(text, sizeof(text), "+%d.%03d", ms / 1000, ms % 1000);
        return text;
    }

    /// The order, gaps, pits and tyres of a race.
    void writeRace(JsonObject timing, const int lap) {
        const bool passed = runningMs() >= PassMs || state == State::Finished || state == State::Closed;
        int position = 0, toLeader = 0;
        // Once in the order of the table above, by position
        while (++position <= static_cast<int>(std::size(cars))) {
            const int place = passed && position <= 2 ? 3 - position : position;
            const Car& car = *std::find_if(std::begin(cars), std::end(cars), [&](const Car& c) { return c.position == place; });
            const int gap = position == 2 ? 2155 : position == 4 && runningMs() >= CatchUpMs ? 337 : car.gapMs;
            auto line = timing["TimingData"]["Lines"][car.number].to<JsonObject>();
            line["Position"] = std::to_string(position);
            const bool retired = position == static_cast<int>(std::size(cars));
            line["Retired"] = retired;
            line["InPit"] = position == 7 && lap % 4 == 3;
            line["PitOut"] = false;
            line["NumberOfPitStops"] = car.tyreSince < 0 ? 1 : 0;
            if (position == 1) {
                line["GapToLeader"] = "LAP " + std::to_string(lap);
                line["IntervalToPositionAhead"]["Value"] = "LAP " + std::to_string(lap);
            } else if (gap < 0) {
                line["GapToLeader"] = "1L";
                line["IntervalToPositionAhead"]["Value"] = "1L";
            } else {
                toLeader += gap;
                line["GapToLeader"] = seconds(toLeader);
                line["IntervalToPositionAhead"]["Value"] = seconds(gap);
            }
        }
        for (const Car& car : cars) {
            auto app = timing["TimingAppData"]["Lines"][car.number].to<JsonObject>();
            app["GridPos"] = car.grid;
            if (car.tyreSince < 0) app["Stints"].add<JsonObject>()["Compound"] = "SOFT";
            auto stint = app["Stints"].add<JsonObject>();
            stint["Compound"] = car.tyre;
            stint["TotalLaps"] = lap - 1 - car.tyreSince;
        }
    }

    void writeSample(JsonObject data, const int flag, const bool pitClosed) {
        if (state == State::NoSession) {
            data["f1LiveTimingState"] = nullptr;
            return;
        }
        auto timing = data["f1LiveTimingState"].to<JsonObject>();
        timing["SessionInfo"]["Meeting"]["Name"] = "Canadian Grand Prix";
        timing["SessionInfo"]["Type"] = session->type;
        timing["SessionInfo"]["Name"] = session->name;
        timing["SessionStatus"]["Status"] = sessionStatus();
        timing["TrackStatus"]["Status"] = flag;
        if (pitClosed) timing["RaceControlMessages"]["Messages"][0]["Message"] = "PIT LANE CLOSED";

        for (const Car& car : cars) {
            timing["DriverList"][car.number]["Tla"] = car.code;
            timing["DriverList"][car.number]["LastName"] = car.name;
            timing["DriverList"][car.number]["CountryCode"] = car.country;
            timing["DriverList"][car.number]["TeamColour"] = car.colour;
        }
        timing["SessionInfo"]["Meeting"]["Country"]["Code"] = "CAN";
        if (session->laps) {
            const bool over = state == State::Finished || state == State::Closed;
            const int lap = over ? session->laps : static_cast<int>(1 + runningMs() / 15000 % session->laps);
            timing["LapCount"]["CurrentLap"] = lap;
            timing["LapCount"]["TotalLaps"] = session->laps;
            writeRace(timing, lap);
            return;
        }
        if (session->minutes) {
            const bool paused = state == State::PlayerPaused;
            timing["ExtrapolatedClock"]["Utc"] = isoUtc(since);
            // Time running out ends the session, see sessionStatus()
            timing["ExtrapolatedClock"]["Remaining"] = duration(timeLeft() > 0 ? remaining : 0);
            timing["ExtrapolatedClock"]["Extrapolating"] = paused || (state == State::Running && timeLeft() > 0);
            data["f1LiveTimingClock"]["paused"] = paused;
            data["f1LiveTimingClock"]["trackTime"] = since;
            data["f1LiveTimingClock"]["systemTime"] = since;
        }
        // Before the start there is no part and no lap time yet
        if (state == State::NotStarted) return;
        if (session->part) timing["TimingData"]["SessionPart"] = session->part;
        for (const Car& car : cars) {
            auto line = timing["TimingData"]["Lines"][car.number].to<JsonObject>();
            line["Position"] = car.position;
            line["BestLapTime"]["Value"] = car.laps[0];
            for (int part = 0; part < session->part; ++part) line["BestLapTimes"][part]["Value"] = car.laps[part];
            timing["TimingAppData"]["Lines"][car.number]["Stints"][0]["Compound"] = car.tyre;
        }
    }

    /// The firmware's filter without what its query didn't ask for: MultiViewer wouldn't send
    /// that, but a recording or a sample may have it.
    JsonDocument askedFor(const String& request, JsonDocument filter) {
        // The filter takes the clock as a whole, while the query names its fields
        if (filter["data"]["f1LiveTimingClock"] == true) {
            auto clock = filter["data"]["f1LiveTimingClock"].to<JsonObject>();
            for (const char* field : {"paused", "trackTime", "systemTime"}) clock[field] = true;
        }
        JsonDocument asked = filter;
        const auto drop = [&](JsonObjectConst from, JsonObject to) {
            for (const JsonPairConst field : from) {
                if (request.find(field.key().c_str()) == String::npos) to.remove(field.key());
            }
        };
        drop(filter["data"], asked["data"]);
        drop(filter["data"]["f1LiveTimingClock"], asked["data"]["f1LiveTimingClock"]);
        drop(filter["data"]["f1LiveTimingState"], asked["data"]["f1LiveTimingState"]);
        return asked;
    }
}

int f1Response(const String& request, const int flag, const bool pitClosed, JsonDocument& doc, const JsonDocument* filter) {
    std::string reply;
    if (recording) {
        char* text = recordedReply(static_cast<double>(SystemClock::epochMs()));
        reply = text;
        free(text);
    } else {
        JsonDocument sample;
        writeSample(sample["data"].to<JsonObject>(), flag, pitClosed);
        serializeJson(sample, reply);
    }
    const JsonDocument asked = askedFor(request, *filter);
    return deserializeJson(doc, reply, DeserializationOption::Filter(asked)) ? HttpInvalidJson : HTTP_CODE_OK;
}

extern "C" {
    /// Shows a sample session (see sessions and State). The clock and laps carry on from where
    /// they were when only the state changes, and start over with another session.
    EMSCRIPTEN_KEEPALIVE void selectF1Session(const int index, const int newState) {
        remaining = timeLeft();
        since = SystemClock::epochMs();
        ranMs = runningMs();
        startedMs = millis();
        const auto next = static_cast<State>(newState);
        const Session* chosen = &sessions[index];
        const bool over = next == State::Finished || next == State::Closed;
        const bool restart = chosen != session || next == State::NotStarted;
        if (over || restart) ranMs = 0;
        if (over) remaining = 0;
        else if (restart || remaining == 0) remaining = chosen->minutes * 60000;
        session = chosen;
        state = next;
        recording = false;
        refreshTask("f1");
    }

    /// Plays Module.recordedReply(epoch) instead of a sample, from the next frame on.
    EMSCRIPTEN_KEEPALIVE void playF1Recording() {
        remaining = timeLeft();
        ranMs = runningMs();
        recording = true;
        refreshTask("f1");
    }
}
