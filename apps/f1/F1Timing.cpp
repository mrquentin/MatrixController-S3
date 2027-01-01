#include "F1Timing.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace F1 {
    namespace {
        bool contains(const std::string& text, const char* part) {
            return text.find(part) != std::string::npos;
        }

        // Days since 1970-01-01 for a proleptic Gregorian date (Howard Hinnant's days_from_civil)
        int64_t daysFromCivil(int64_t year, const unsigned month, const unsigned day) {
            year -= month <= 2;
            const int64_t era = (year >= 0 ? year : year - 399) / 400;
            const auto yearOfEra = static_cast<unsigned>(year - era * 400);
            const unsigned dayOfYear = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
            const unsigned dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
            return era * 146097 + static_cast<int64_t>(dayOfEra) - 719468;
        }

        /// Reads a fraction of a second after the '.' into milliseconds, ignoring extra digits.
        int64_t readMillis(const char*& p) {
            int64_t millis = 0;
            int digits = 0;
            while (isdigit(static_cast<unsigned char>(*p))) {
                if (digits < 3) millis = millis * 10 + (*p - '0');
                ++digits;
                ++p;
            }
            for (; digits < 3; ++digits) millis *= 10;
            return millis;
        }
    }

    namespace {
        bool isQualifying(const SessionKind kind) {
            return kind == SessionKind::Qualifying || kind == SessionKind::SprintQualifying;
        }

        /// Sessions that show the top drivers, which needs TimingData and DriverList
        bool showsTopDrivers(const SessionKind kind) {
            return kind == SessionKind::Practice || isQualifying(kind);
        }
    }

    SessionKind sessionKind(const std::string& type, const std::string& name) {
        // Sprint qualifying was called "Sprint Shootout" in 2023
        const bool sprint = contains(name, "Sprint");
        if (contains(type, "Practice")) return SessionKind::Practice;
        if (contains(type, "Qualifying") || contains(name, "Qualifying") || contains(name, "Shootout")) {
            return sprint ? SessionKind::SprintQualifying : SessionKind::Qualifying;
        }
        if (contains(type, "Race")) return sprint ? SessionKind::Sprint : SessionKind::Race;
        return SessionKind::Unknown;
    }

    bool parseIsoUtc(const char* text, int64_t& ms) {
        if (!text) return false;
        int year, month, day, hour, minute, second, consumed = 0;
        if (sscanf(text, "%4d-%2d-%2dT%2d:%2d:%2d%n", &year, &month, &day, &hour, &minute, &second, &consumed) != 6) {
            return false;
        }
        const char* p = text + consumed;
        int64_t millis = 0;
        if (*p == '.') {
            ++p;
            millis = readMillis(p);
        }

        const int64_t days = daysFromCivil(year, static_cast<unsigned>(month), static_cast<unsigned>(day));
        ms = ((days * 24 + hour) * 60 + minute) * 60 * 1000 + static_cast<int64_t>(second) * 1000 + millis;
        return true;
    }

    bool parseDuration(const char* text, int64_t& ms) {
        if (!text) return false;
        int parts[3] = {0, 0, 0};
        int count = 0;
        const char* p = text;
        while (count < 3) {
            if (!isdigit(static_cast<unsigned char>(*p))) return false;
            int value = 0;
            while (isdigit(static_cast<unsigned char>(*p))) value = value * 10 + (*p++ - '0');
            parts[count++] = value;
            if (*p != ':') break;
            ++p;
        }
        if (count < 2) return false;

        int64_t millis = 0;
        if (*p == '.') {
            ++p;
            millis = readMillis(p);
        }

        // "MM:SS" or "HH:MM:SS"
        const int hours = count == 3 ? parts[0] : 0;
        const int minutes = count == 3 ? parts[1] : parts[0];
        const int seconds = count == 3 ? parts[2] : parts[1];
        ms = ((static_cast<int64_t>(hours) * 60 + minutes) * 60 + seconds) * 1000 + millis;
        return true;
    }

    std::string buildQuery(const LiveState* last) {
        std::string topics = "SessionInfo SessionStatus TrackStatus LapCount ExtrapolatedClock";
        if (last) {
            // SessionPart (qualifying) and Lines are in TimingData, the driver codes in DriverList
            if (showsTopDrivers(last->kind)) topics += " TimingData DriverList";
        }
        // Grows to hundreds of messages over a race, but it is the only source for double yellows
        // and pit lane closures; the response filter keeps only a few short fields of each
        topics += " RaceControlMessages";
        return "{ f1LiveTimingState { " + topics + " } f1LiveTimingClock { paused trackTime systemTime } }";
    }

    void buildResponseFilter(JsonDocument& filter) {
        JsonObject timing = filter["data"]["f1LiveTimingState"].to<JsonObject>();
        timing["SessionInfo"]["Meeting"]["Name"] = true;
        timing["SessionInfo"]["Type"] = true;
        timing["SessionInfo"]["Name"] = true;
        timing["SessionInfo"]["Number"] = true;
        timing["SessionStatus"]["Status"] = true;
        timing["TrackStatus"]["Status"] = true;
        timing["LapCount"] = true;
        timing["ExtrapolatedClock"] = true;
        timing["TimingData"]["SessionPart"] = true;
        // "*" matches every car number
        timing["TimingData"]["Lines"]["*"]["Position"] = true;
        timing["TimingData"]["Lines"]["*"]["BestLapTime"]["Value"] = true;
        // Qualifying: one best time per part, [0] applies to every element
        timing["TimingData"]["Lines"]["*"]["BestLapTimes"][0]["Value"] = true;
        timing["DriverList"]["*"]["Tla"] = true;
        timing["DriverList"]["*"]["TeamColour"] = true;
        // Messages is an array; [0] applies to every element
        timing["RaceControlMessages"]["Messages"][0]["Flag"] = true;
        timing["RaceControlMessages"]["Messages"][0]["Scope"] = true;
        timing["RaceControlMessages"]["Messages"][0]["Sector"] = true;
        timing["RaceControlMessages"]["Messages"][0]["Message"] = true;
        filter["data"]["f1LiveTimingClock"] = true;
    }

    bool parseLiveState(const Json& data, const uint32_t fetchedAtMs, const int64_t hostNowMs, LiveState& state) {
        const Json timing = data["f1LiveTimingState"];
        const Json info = timing["SessionInfo"];
        if (info.isNull()) return false;

        state = LiveState{};
        state.fetchedAtMs = fetchedAtMs;
        state.meeting = info["Meeting"]["Name"].text();
        const std::string name = info["Name"].text();
        state.kind = sessionKind(info["Type"].text(), name);
        if (state.kind == SessionKind::Practice) {
            state.practiceNumber = static_cast<int>(info["Number"].integer());
            // Fall back to the digit in "Practice 2"
            if (state.practiceNumber == 0) {
                for (const char c : name) {
                    if (isdigit(static_cast<unsigned char>(c))) {
                        state.practiceNumber = c - '0';
                        break;
                    }
                }
            }
        }

        state.sessionStatus = timing["SessionStatus"]["Status"].text();
        state.trackStatus = static_cast<int>(timing["TrackStatus"]["Status"].integer());
        state.currentLap = static_cast<int>(timing["LapCount"]["CurrentLap"].integer());
        state.totalLaps = static_cast<int>(timing["LapCount"]["TotalLaps"].integer());
        state.qualifyingPart = static_cast<int>(timing["TimingData"]["SessionPart"].integer());

        // Replay the flag messages per marshal sector: a yellow or double yellow holds until that
        // sector (or the whole track) is cleared. There may be hundreds, so their texts aren't copied
        constexpr int MaxSectors = 64;
        enum : uint8_t { NoFlag, YellowFlag, DoubleYellowFlag };
        uint8_t sectors[MaxSectors] = {};
        for (const Json& message : timing["RaceControlMessages"]["Messages"]) {
            applyPitMessage(message["Message"], state);

            const Json flag = message["Flag"];
            if (flag.isNull()) continue;
            const Json scope = message["Scope"];
            const bool clear = flag.equals("CLEAR") || flag.equals("GREEN");
            if (scope.equals("Track")) {
                if (clear) memset(sectors, NoFlag, sizeof(sectors));
            } else if (scope.equals("Sector")) {
                const int64_t sector = message["Sector"].integer(-1);
                if (sector < 0 || sector >= MaxSectors) continue;
                if (clear) sectors[sector] = NoFlag;
                else if (flag.equals("DOUBLE YELLOW")) sectors[sector] = DoubleYellowFlag;
                else if (flag.equals("YELLOW")) sectors[sector] = YellowFlag;
            }
        }
        for (const uint8_t sector : sectors) state.doubleYellow |= sector == DoubleYellowFlag;

        // TimingData.Lines and DriverList are both keyed by car number
        const Json drivers = timing["DriverList"];
        bool filled[TopCount] = {};
        for (const Json& line : timing["TimingData"]["Lines"]) {
            const int64_t position = line["Position"].integer();
            if (position < 1 || position > TopCount) continue;

            Driver& driver = state.top[position - 1];
            const std::string number = line.key();
            const Json details = drivers[number.c_str()];
            driver.code = details["Tla"].text(number.c_str());
            // In qualifying, the time that counts is the best one in the current part ("--" until set);
            // BestLapTime is the best of the whole session
            const Json partTimes = line["BestLapTimes"];
            if (state.qualifyingPart > 0 && !partTimes.isNull()) {
                driver.bestLap = partTimes[static_cast<size_t>(state.qualifyingPart - 1)]["Value"].text();
            } else {
                driver.bestLap = line["BestLapTime"]["Value"].text();
            }
            const Json colour = details["TeamColour"];
            if (!colour.isNull()) driver.teamColor = strtoul(colour.text().c_str(), nullptr, 16);
            filled[position - 1] = true;
        }
        while (state.topCount < TopCount && filled[state.topCount]) ++state.topCount;

        const Json clock = timing["ExtrapolatedClock"];
        state.hasClock = parseDuration(clock["Remaining"].text().c_str(), state.remainingMs) &&
                         parseIsoUtc(clock["Utc"].text().c_str(), state.clockUtcMs);
        state.extrapolating = clock["Extrapolating"].boolean();

        const Json trackClock = data["f1LiveTimingClock"];
        state.trackTimeMs = trackClock["trackTime"].integer();
        state.clockPaused = trackClock["paused"].boolean();
        // trackTime was taken at systemTime (last play/seek), so move it on to now while playing.
        // The board's and the PC's clocks are both NTP-synced, which is close enough for a 1 s display
        const int64_t systemTimeMs = trackClock["systemTime"].integer();
        if (!state.clockPaused && hostNowMs > 0 && systemTimeMs > 0 && state.trackTimeMs > 0) {
            state.trackTimeMs += hostNowMs - systemTimeMs;
        }
        return true;
    }

    int32_t ageMs(const LiveState& state, const uint32_t nowMs) {
        // Subtracted unsigned, so it stays right when millis() starts over at 0
        return static_cast<int32_t>(nowMs - state.fetchedAtMs);
    }

    int64_t remainingMs(const LiveState& state, const uint32_t nowMs) {
        if (!state.hasClock) return -1;
        if (!state.extrapolating || state.trackTimeMs == 0) return state.remainingMs;

        // Track time now: the fetched track time, moved on by the time since the fetch unless paused
        const int64_t trackNow = state.trackTimeMs + (state.clockPaused ? 0 : std::max<int32_t>(ageMs(state, nowMs), 0));
        const int64_t remaining = state.remainingMs - (trackNow - state.clockUtcMs);
        if (remaining < 0) return 0;
        return remaining > state.remainingMs ? state.remainingMs : remaining;
    }

    Flag currentFlag(const LiveState& state) {
        // In this order, "Ends" once the feed closes. The track is green again by then
        for (const char* over : {"Finished", "Finalised", "Ends"}) {
            if (state.sessionStatus == over) return Flag::Chequered;
        }
        switch (state.trackStatus) {
            case 1: return Flag::Green;
            case 2: return state.doubleYellow ? Flag::DoubleYellow : Flag::Yellow;
            case 4: return Flag::SafetyCar;
            case 5: return Flag::Red;
            case 6: return Flag::VirtualSafetyCar;
            case 7: return Flag::VscEnding;
            default: return Flag::None;
        }
    }

    void applyPitMessage(const Json& message, LiveState& state) {
        if (!message.contains("PIT") || message.contains("WILL")) return;
        const bool closed = message.contains("CLOSED");
        if (!closed && !message.contains("OPEN")) return;

        bool entry = message.contains("ENTRY");
        bool exit = message.contains("EXIT");
        // "PIT LANE CLOSED": both ends
        if (!entry && !exit && message.contains("PIT LANE")) entry = exit = true;
        if (entry) state.pitEntryClosed = closed;
        if (exit) state.pitExitClosed = closed;
    }

    PitLane pitLane(const LiveState& state) {
        const Flag flag = currentFlag(state);
        if (flag == Flag::Chequered) return PitLane::Open;
        // The pit exit is closed while the session is red flagged, message or not
        const bool exitClosed = state.pitExitClosed || flag == Flag::Red || state.sessionStatus == "Aborted";
        if (state.pitEntryClosed) return exitClosed ? PitLane::Closed : PitLane::EntryClosed;
        return exitClosed ? PitLane::ExitClosed : PitLane::Open;
    }

    void formatClock(const int64_t ms, char* out, const size_t size) {
        // Round up, like the official timing: "0:01" until the clock actually reaches zero
        const int64_t totalSeconds = ms <= 0 ? 0 : (ms + 999) / 1000;
        const auto hours = static_cast<int>(totalSeconds / 3600);
        const auto minutes = static_cast<int>(totalSeconds / 60 % 60);
        const auto seconds = static_cast<int>(totalSeconds % 60);
        if (hours > 0) {
            snprintf(out, size, "%d:%02d:%02d", hours, minutes, seconds);
        } else {
            snprintf(out, size, "%02d:%02d", minutes, seconds);
        }
    }

    std::string shortMeetingName(const std::string& meeting) {
        std::string name = meeting;
        const auto position = name.find("Grand Prix");
        if (position != std::string::npos) name.replace(position, strlen("Grand Prix"), "GP");
        return name;
    }
}
