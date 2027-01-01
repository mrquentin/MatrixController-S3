#pragma once

#ifndef _F1TIMING_h
#define _F1TIMING_h

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <ArduinoJson.h>
#include "matrix/Json.h"

/// Reads F1 live timing as served by MultiViewer's GraphQL API (f1LiveTimingState and
/// f1LiveTimingClock). Pure parsing and time math, no networking or drawing, so it can be tested
/// off the board.
namespace F1 {
    enum class SessionKind : uint8_t { Practice, Qualifying, SprintQualifying, Sprint, Race, Unknown };

    /// What the bottom band shows, from most to least important.
    enum class Flag : uint8_t { None, Green, Yellow, DoubleYellow, SafetyCar, VirtualSafetyCar, VscEnding, Red, Chequered };

    /// Which ends of the pit lane are closed.
    enum class PitLane : uint8_t { Open, EntryClosed, ExitClosed, Closed };

    struct Driver {
        int number = 0;               // the car's
        std::string code;             // three-letter code, e.g. "VER"
        std::string lastName;         // in capitals, the code if unknown
        std::string country;          // e.g. "NED", empty if unknown
        uint32_t teamColor = 0xFFFFFF;
        std::string bestLap;          // e.g. "1:17.432", empty before a timed lap (in qualifying: in this part)

        // Races only
        std::string gapToLeader;      // e.g. "+12.345" or "1L", as the timing gives it
        std::string interval;         // the same, to the car ahead
        int gridPosition = 0;         // 0 if unknown
        int pitStops = 0;
        bool inPit = false;
        bool pitOut = false;          // on the lap out of the pits
        bool retired = false;         // or stopped on track

        char tyre = '\0';             // S, M, H, I or W, '\0' if unknown
        int tyreLaps = 0;
    };

    constexpr int MaxDrivers = 24;

    struct LiveState {
        std::string meeting;          // e.g. "Italian Grand Prix"
        SessionKind kind = SessionKind::Unknown;
        int practiceNumber = 0;       // 1-3 for practice sessions
        std::string sessionStatus;    // "Inactive", "Started", "Aborted", "Finished", "Finalised", "Ends"
        int trackStatus = 0;          // 1 clear, 2 yellow, 4 SC, 5 red, 6 VSC, 7 VSC ending
        // TrackStatus only says "yellow"; whether a sector has a double yellow comes from the race
        // control messages, which are only fetched while TrackStatus is yellow
        bool doubleYellow = false;
        // Pit lane closures, from the race control messages ("PIT EXIT CLOSED", "PIT ENTRY OPEN"...)
        bool pitEntryClosed = false;
        bool pitExitClosed = false;
        int currentLap = 0;           // 0 when the session has no lap count
        int totalLaps = 0;
        int qualifyingPart = 0;       // 1-3 during (sprint) qualifying, 0 otherwise

        std::string country;          // where the session is, e.g. "ITA"

        // In order of position, only filled when TimingData.Lines and DriverList were fetched. Ends before
        // the first position nobody has, which happens while the timing is being updated
        std::vector<Driver> drivers;

        // Session clock: remainingMs was the time left at clockUtcMs (track time)
        bool hasClock = false;
        int64_t remainingMs = 0;
        bool extrapolating = false;   // true while the clock is running
        int64_t clockUtcMs = 0;

        // Track time when the data was fetched (follows MultiViewer's video, replays included)
        int64_t trackTimeMs = 0;
        bool clockPaused = false;
        uint32_t fetchedAtMs = 0;     // board millis() when the data was fetched
    };

    /// How old the data is at board time nowMs. Slightly negative when it was fetched after the frame
    /// being drawn took its time.
    int32_t ageMs(const LiveState& state, uint32_t nowMs);

    /// GraphQL query for the next poll. last is the previous answer (nullptr if none): its session
    /// session type decides which of the large topics are worth fetching.
    std::string buildQuery(const LiveState* last);

    [[nodiscard]] bool isRace(SessionKind kind);
    [[nodiscard]] bool isQualifying(SessionKind kind);
    /// True once the session is over.
    [[nodiscard]] bool isOver(const LiveState& state);
    /// True before the session's start.
    [[nodiscard]] bool isBeforeStart(const LiveState& state);

    /// A gap like "+0.353" or "+1:02.345" in ms, or -1 for anything else ("LAP 12", "1L", "").
    int32_t gapMs(const std::string& gap);

    /// Filter for the GraphQL response that keeps only what parseLiveState reads, so large topics
    /// like TimingData never take more memory than the few fields used.
    void buildResponseFilter(JsonDocument& filter);

    /// Parses the "data" object of the GraphQL response. Returns false if there is no session.
    /// hostNowMs is the current time in ms since the epoch (from NTP), or 0 if unknown: MultiViewer's
    /// trackTime is only refreshed on play/seek, paired with the host time it was taken at, so the
    /// track time now is trackTime + (now - systemTime).
    bool parseLiveState(const Json& data, uint32_t fetchedAtMs, int64_t hostNowMs, LiveState& state);

    /// Time left in the session at board time nowMs, or -1 if the session has no clock.
    int64_t remainingMs(const LiveState& state, uint32_t nowMs);

    Flag currentFlag(const LiveState& state);

    /// Pit lane closures to show: the race control messages, plus the pit exit closed under a red
    /// flag. Open once the session is over.
    PitLane pitLane(const LiveState& state);

    /// Applies one race control message to the pit lane state, if it opens or closes the pit entry
    /// or exit. Announcements like "PIT EXIT WILL OPEN AT 15:10" change nothing.
    void applyPitMessage(const Json& message, LiveState& state);

    SessionKind sessionKind(const std::string& type, const std::string& name);

    /// "2024-09-01T13:05:12.345Z" to milliseconds since the epoch. Fractions and the Z are optional.
    bool parseIsoUtc(const char* text, int64_t& ms);

    /// "01:23:45", "23:45" or "01:23:45.678" to milliseconds.
    bool parseDuration(const char* text, int64_t& ms);

    /// Session clock text: "1:02:03" from one hour up, "12:34" below.
    void formatClock(int64_t ms, char* out, size_t size);

    /// Shortens "Grand Prix" to "GP" so meeting names fit on one line.
    std::string shortMeetingName(const std::string& meeting);
}

#endif
