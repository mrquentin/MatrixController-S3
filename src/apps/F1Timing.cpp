#include "apps/F1Timing.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "apps/F1Look.h"

namespace F1 {
    namespace {
        /// Integers arrive as numbers or as strings depending on the field (TrackStatus.Status
        /// is "1", GraphQL BigInts may be strings), so accept both.
        int64_t readInt(const JsonVariantConst value, const int64_t fallback = 0) {
            if (value.is<int64_t>()) return value.as<int64_t>();
            if (const char* text = value.as<const char*>()) {
                char* end = nullptr;
                const long long parsed = strtoll(text, &end, 10);
                if (end != text) return parsed;
            }
            return fallback;
        }

        bool contains(const char* text, const char* part) {
            return text && strstr(text, part) != nullptr;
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

    bool isRace(const SessionKind kind) { return kind == SessionKind::Race || kind == SessionKind::Sprint; }

    bool isQualifying(const SessionKind kind) {
        return kind == SessionKind::Qualifying || kind == SessionKind::SprintQualifying;
    }

    bool isOver(const LiveState& state) { return currentFlag(state) == Flag::Chequered; }

    bool isBeforeStart(const LiveState& state) { return state.sessionStatus == "Inactive"; }

    int32_t gapMs(const std::string& gap) {
        const char* p = gap.c_str();
        if (*p == '+') ++p;
        int64_t ms;
        if (parseDuration(p, ms)) return static_cast<int32_t>(ms);

        if (!isdigit(static_cast<unsigned char>(*p))) return -1;
        int32_t seconds = 0;
        while (isdigit(static_cast<unsigned char>(*p)) && seconds < 100000) seconds = seconds * 10 + (*p++ - '0');
        if (*p != '.') return -1;
        ++p;
        const auto millis = static_cast<int32_t>(readMillis(p));
        return *p == '\0' ? seconds * 1000 + millis : -1;
    }

    SessionKind sessionKind(const char* type, const char* name) {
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
            // SessionPart (qualifying) and Lines are in TimingData, the driver names in DriverList, the tyres
            // and the grid in TimingAppData
            if (last->kind != SessionKind::Unknown) topics += " TimingData DriverList TimingAppData";
        }
        // Grows to hundreds of messages over a race, but it is the only source for double yellows
        // and pit lane closures; the response filter keeps only a few short fields of each
        topics += " RaceControlMessages";
        return "{ f1LiveTimingState { " + topics + " } f1LiveTimingClock { paused trackTime systemTime } }";
    }

    void buildResponseFilter(JsonDocument& filter) {
        JsonObject timing = filter["data"]["f1LiveTimingState"].to<JsonObject>();
        timing["SessionInfo"]["Meeting"]["Name"] = true;
        timing["SessionInfo"]["Meeting"]["Country"]["Code"] = true;
        timing["SessionInfo"]["Type"] = true;
        timing["SessionInfo"]["Name"] = true;
        timing["SessionInfo"]["Number"] = true;
        timing["SessionStatus"]["Status"] = true;
        timing["TrackStatus"]["Status"] = true;
        timing["LapCount"] = true;
        timing["ExtrapolatedClock"] = true;
        timing["TimingData"]["SessionPart"] = true;
        // "*" matches every car number
        JsonObject line = timing["TimingData"]["Lines"]["*"].to<JsonObject>();
        for (const char* field : {"Position", "GapToLeader", "InPit", "PitOut", "NumberOfPitStops", "Retired", "Stopped"}) {
            line[field] = true;
        }
        line["IntervalToPositionAhead"]["Value"] = true;
        line["BestLapTime"]["Value"] = true;
        // Qualifying: one best time per part, [0] applies to every element
        line["BestLapTimes"][0]["Value"] = true;
        for (const char* field : {"Tla", "LastName", "CountryCode", "TeamColour"}) timing["DriverList"]["*"][field] = true;
        timing["TimingAppData"]["Lines"]["*"]["GridPos"] = true;
        timing["TimingAppData"]["Lines"]["*"]["Stints"][0]["Compound"] = true;
        timing["TimingAppData"]["Lines"]["*"]["Stints"][0]["TotalLaps"] = true;
        // Messages is an array; [0] applies to every element
        timing["RaceControlMessages"]["Messages"][0]["Flag"] = true;
        timing["RaceControlMessages"]["Messages"][0]["Scope"] = true;
        timing["RaceControlMessages"]["Messages"][0]["Sector"] = true;
        timing["RaceControlMessages"]["Messages"][0]["Message"] = true;
        timing["RaceControlMessages"]["Messages"][0]["Lap"] = true;
        filter["data"]["f1LiveTimingClock"] = true;
    }

    namespace {
        void readDrivers(const JsonObjectConst timing, LiveState& state) {
            // All three topics are keyed by car number
            const JsonObjectConst names = timing["DriverList"];
            const JsonObjectConst tyres = timing["TimingAppData"]["Lines"];
            bool filled[MaxDrivers] = {};
            for (const JsonPairConst entry : timing["TimingData"]["Lines"].as<JsonObjectConst>()) {
                const JsonObjectConst line = entry.value();
                const auto position = readInt(line["Position"]);
                if (position < 1 || position > MaxDrivers) continue;
                if (state.drivers.size() < static_cast<size_t>(position)) state.drivers.resize(position);

                Driver driver;
                const char* number = entry.key().c_str();
                driver.number = atoi(number);
                const JsonObjectConst name = names[number];
                driver.code = name["Tla"] | number;
                driver.lastName = plainCapitals(name["LastName"] | driver.code.c_str());
                driver.country = name["CountryCode"] | "";
                if (driver.country.empty()) driver.country = countryOfDriver(driver.code);
                if (const char* colour = name["TeamColour"]) driver.teamColor = strtoul(colour, nullptr, 16);

                // In qualifying, the time that counts is the best one in the current part ("--" until set);
                // BestLapTime is the best of the whole session
                const JsonArrayConst partTimes = line["BestLapTimes"];
                if (state.qualifyingPart > 0 && !partTimes.isNull()) {
                    driver.bestLap = partTimes[state.qualifyingPart - 1]["Value"] | "";
                } else {
                    driver.bestLap = line["BestLapTime"]["Value"] | "";
                }

                driver.gapToLeader = line["GapToLeader"] | "";
                driver.interval = line["IntervalToPositionAhead"]["Value"] | "";
                driver.pitStops = static_cast<int>(readInt(line["NumberOfPitStops"]));
                driver.inPit = line["InPit"] | false;
                driver.pitOut = line["PitOut"] | false;
                driver.retired = (line["Retired"] | false) || (line["Stopped"] | false);

                driver.gridPosition = static_cast<int>(readInt(tyres[number]["GridPos"]));
                const JsonArrayConst stints = tyres[number]["Stints"];
                if (stints.size() > 0) {
                    const JsonObjectConst stint = stints[stints.size() - 1];
                    const char* compound = stint["Compound"] | "";
                    // "UNKNOWN" until the team's choice is known
                    if (*compound && strchr("SMHIW", *compound)) driver.tyre = *compound;
                    driver.tyreLaps = static_cast<int>(readInt(stint["TotalLaps"]));
                }

                state.drivers[position - 1] = std::move(driver);
                filled[position - 1] = true;
            }
            size_t known = 0;
            while (known < state.drivers.size() && filled[known]) ++known;
            state.drivers.resize(known);
        }
    }

    bool parseLiveState(const JsonObjectConst data, const uint32_t fetchedAtMs, const int64_t hostNowMs,
                        LiveState& state) {
        const JsonObjectConst timing = data["f1LiveTimingState"];
        const JsonObjectConst info = timing["SessionInfo"];
        if (info.isNull()) return false;

        state = LiveState{};
        state.fetchedAtMs = fetchedAtMs;
        state.meeting = info["Meeting"]["Name"] | "";
        state.country = info["Meeting"]["Country"]["Code"] | "";
        const char* type = info["Type"] | "";
        const char* name = info["Name"] | "";
        state.kind = sessionKind(type, name);
        if (state.kind == SessionKind::Practice) {
            state.practiceNumber = static_cast<int>(readInt(info["Number"]));
            // Fall back to the digit in "Practice 2"
            if (state.practiceNumber == 0) {
                for (const char* p = name; *p; ++p) {
                    if (isdigit(static_cast<unsigned char>(*p))) {
                        state.practiceNumber = *p - '0';
                        break;
                    }
                }
            }
        }

        state.sessionStatus = timing["SessionStatus"]["Status"] | "";
        state.trackStatus = static_cast<int>(readInt(timing["TrackStatus"]["Status"]));
        state.currentLap = static_cast<int>(readInt(timing["LapCount"]["CurrentLap"]));
        state.totalLaps = static_cast<int>(readInt(timing["LapCount"]["TotalLaps"]));
        state.qualifyingPart = static_cast<int>(readInt(timing["TimingData"]["SessionPart"]));

        // Replay the flag messages per marshal sector: a yellow or double yellow holds until that
        // sector (or the whole track) is cleared
        constexpr int MaxSectors = 64;
        enum : uint8_t { NoFlag, YellowFlag, DoubleYellowFlag };
        uint8_t sectors[MaxSectors] = {};
        for (const JsonObjectConst message : timing["RaceControlMessages"]["Messages"].as<JsonArrayConst>()) {
            applyPitMessage(message["Message"] | "", state);
            // The exit closes half an hour before a race, and nothing says that it opened again after the start
            const auto lap = readInt(message["Lap"], -1);
            if (isRace(state.kind) && !isBeforeStart(state) && (lap == 0 || lap == 1)) state.pitExitClosed = false;

            const char* flag = message["Flag"] | "";
            const char* scope = message["Scope"] | "";
            const bool clear = strcmp(flag, "CLEAR") == 0 || strcmp(flag, "GREEN") == 0;
            if (strcmp(scope, "Track") == 0) {
                if (clear) memset(sectors, NoFlag, sizeof(sectors));
            } else if (strcmp(scope, "Sector") == 0) {
                const auto sector = readInt(message["Sector"], -1);
                if (sector < 0 || sector >= MaxSectors) continue;
                if (clear) sectors[sector] = NoFlag;
                else if (strcmp(flag, "DOUBLE YELLOW") == 0) sectors[sector] = DoubleYellowFlag;
                else if (strcmp(flag, "YELLOW") == 0) sectors[sector] = YellowFlag;
            }
        }
        for (const uint8_t sector : sectors) state.doubleYellow |= sector == DoubleYellowFlag;

        readDrivers(timing, state);

        const JsonObjectConst clock = timing["ExtrapolatedClock"];
        state.hasClock = parseDuration(clock["Remaining"] | "", state.remainingMs) &&
                         parseIsoUtc(clock["Utc"] | "", state.clockUtcMs);
        state.extrapolating = clock["Extrapolating"] | false;

        const JsonObjectConst trackClock = data["f1LiveTimingClock"];
        state.trackTimeMs = readInt(trackClock["trackTime"]);
        state.clockPaused = trackClock["paused"] | false;
        // trackTime was taken at systemTime (last play/seek), so move it on to now while playing.
        // The board's and the PC's clocks are both NTP-synced, which is close enough for a 1 s display
        const int64_t systemTimeMs = readInt(trackClock["systemTime"]);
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

    void applyPitMessage(const char* message, LiveState& state) {
        if (!contains(message, "PIT") || contains(message, "WILL")) return;
        const bool closed = contains(message, "CLOSED");
        if (!closed && !contains(message, "OPEN")) return;

        bool entry = contains(message, "ENTRY");
        bool exit = contains(message, "EXIT");
        // "PIT LANE CLOSED": both ends
        if (!entry && !exit && contains(message, "PIT LANE")) entry = exit = true;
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
