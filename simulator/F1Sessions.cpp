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

    // Made-up drivers and times: position, code, team colour, best lap in each qualifying part
    struct Car { const char* number; int position; const char* code; const char* colour; const char* laps[3]; };
    constexpr Car cars[] = {
        {"101", 2, "BRV", "00A0DE", {"1:13.402", "1:12.913", "1:12.377"}},
        {"102", 1, "ALF", "F58020", {"1:13.127", "1:12.688", "1:12.105"}},
        {"103", 4, "DEL", "229971", {"1:14.006", "1:13.350", ""}},
        {"104", 3, "CHA", "E8002D", {"1:13.815", "1:13.054", ""}},
    };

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

        if (session->laps) {
            const bool over = state == State::Finished || state == State::Closed;
            timing["LapCount"]["CurrentLap"] = over ? session->laps : 1 + runningMs() / 15000 % session->laps;
            timing["LapCount"]["TotalLaps"] = session->laps;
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
            timing["DriverList"][car.number]["Tla"] = car.code;
            timing["DriverList"][car.number]["TeamColour"] = car.colour;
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
