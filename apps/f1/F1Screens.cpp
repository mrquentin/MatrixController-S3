#include "F1Screens.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include "F1Look.h"
#include "display/Shapes.h"
#include "display/Text.h"
#include "matrix/Clock.h"

namespace F1 {
    namespace {
        constexpr const Font& Small = Fonts::Font4x5;

        // Every table: a header with a line under it, a title, the column names, five rows and a strip
        constexpr int32_t HeaderLineY = 8;
        constexpr int32_t TitleY = 10;
        constexpr int32_t ColumnsY = 16;
        constexpr int32_t RowsY = 22;
        constexpr int32_t RowHeight = 7;
        constexpr int32_t StripHeight = 7;
        constexpr int32_t StripY = 57;

        // Columns that every table has
        constexpr int32_t PositionRight = 10;
        constexpr int32_t TeamX = 12;
        constexpr int32_t FlagX = 16;
        constexpr int32_t NameX = 27;

        constexpr Color LineColor{225, 0, 20};
        constexpr Color RowColor{0, 0, 45};
        constexpr Color HeadingColor{90, 110, 170};
        constexpr Color TitleColor{120, 190, 255};
        constexpr Color GainedColor{0, 220, 90};
        constexpr Color LostColor{255, 60, 60};
        constexpr Color EventColor{70, 120, 255};
        constexpr Color PitLightColor{230, 0, 0};

        void drawHeader(IDisplay& display, const std::string_view left, const std::string_view right,
                        const Color line = LineColor) {
            drawText(display, 1, 0, left, Colors::White);
            drawTextRight(display, display.width() - 1, 0, right, Colors::White);
            display.fillRect(0, HeaderLineY, static_cast<int16_t>(display.width()), 1, line);
        }

        /// The title, and a note on the right if there is room for both.
        void drawTitle(IDisplay& display, const std::string_view title, const std::string_view note) {
            drawText(display, 1, TitleY, title, TitleColor, Small);
            if (1 + textWidth(title, Small) + 5 + textWidth(note, Small) < display.width()) {
                drawTextRight(display, display.width() - 1, TitleY, note, TitleColor, Small);
            }
        }

        /// The start of a table row: background, position, team colour and flag. Returns the text's y.
        int32_t drawRowStart(IDisplay& display, const int row, const int position, const uint32_t teamColor,
                             const std::string& country) {
            const int32_t top = RowsY + row * RowHeight;
            if (row % 2 == 0) {
                display.fillRect(0, static_cast<int16_t>(top), static_cast<int16_t>(display.width()), RowHeight, RowColor);
            }
            const int32_t y = top + 1;
            char text[12];
            snprintf(text, sizeof(text), "%d", position);
            drawTextRight(display, PositionRight, y, text, Colors::Silver, Small);
            display.fillRect(TeamX, static_cast<int16_t>(top), 2, RowHeight, Color::fromHex(teamColor));
            drawCountryFlag(display, FlagX, y, country);
            return y;
        }

        /// Places gained since the start: "+2" in green, "-1" in red.
        void drawGained(IDisplay& display, const int32_t x, const int32_t y, const int gained) {
            char text[12];
            snprintf(text, sizeof(text), gained == 0 ? "0" : "%+d", gained);
            drawText(display, x, y, text, gained > 0 ? GainedColor : gained < 0 ? LostColor : HeadingColor, Small);
        }

        void drawArrow(IDisplay& display, const int32_t x, const int32_t y, const int moved) {
            if (moved == 0) return;
            for (int32_t row = 0; row < 3; ++row) {
                const int32_t half = moved > 0 ? row : 2 - row;
                display.fillRect(static_cast<int16_t>(x + 2 - half), static_cast<int16_t>(y + 1 + row),
                                 static_cast<int16_t>(2 * half + 1), 1, moved > 0 ? GainedColor : LostColor);
            }
        }

        Color tyreColor(const char tyre) {
            switch (tyre) {
                case 'S': return {255, 40, 40};
                case 'M': return {255, 210, 0};
                case 'I': return {0, 200, 60};
                case 'W': return {40, 120, 255};
                default: return Colors::White;
            }
        }

        void drawTyre(IDisplay& display, const int32_t x, const int32_t y, const char tyre) {
            if (tyre) drawText(display, x, y, std::string_view(&tyre, 1), tyreColor(tyre), Small);
        }

        /// A gap as the timing gives it, in words where that's clearer: "1L" and "LAP 12" are lapped and leading.
        std::string gapText(const Driver& driver, const int position, const bool toLeader, const bool over) {
            if (driver.retired) return "OUT";
            if (driver.inPit) return "IN PIT";
            if (position == 1) return over ? "WINNER" : "LEADER";
            const std::string& gap = toLeader ? driver.gapToLeader : driver.interval;
            if (gap.find("LAP") != std::string::npos) return "";
            const size_t laps = gap.find('L');
            if (laps == std::string::npos) return gap;
            const int count = atoi(gap.c_str());
            return "+" + std::to_string(count) + (count == 1 ? " LAP" : " LAPS");
        }

        struct FlagStyle {
            const char* strip;
            const char* lines[2];   // full screen: two lines, or one large one if the second is empty
            const char* meaning;
            Color background;
            Color foreground;
        };

        FlagStyle styleFor(const Flag flag) {
            constexpr Color Yellow{255, 210, 0};
            constexpr Color SafetyCar{255, 170, 0};
            switch (flag) {
                case Flag::Green:
                    return {"GREEN FLAG", {"GREEN", "FLAG"}, "TRACK CLEAR", Color{0, 120, 0}, Colors::White};
                case Flag::Yellow: return {"YELLOW FLAG", {"YELLOW", "FLAG"}, "NO OVERTAKING", Yellow, Colors::Black};
                case Flag::DoubleYellow:
                    return {"DOUBLE YELLOW", {"DOUBLE", "YELLOW"}, "BE READY TO STOP", Yellow, Colors::Black};
                case Flag::SafetyCar:
                    return {"SAFETY CAR", {"SAFETY", "CAR"}, "NO OVERTAKING", SafetyCar, Colors::Black};
                case Flag::VirtualSafetyCar:
                    return {"VIRTUAL SAFETY CAR", {"VSC", ""}, "NO OVERTAKING", SafetyCar, Colors::Black};
                case Flag::VscEnding: return {"VSC ENDING", {"VSC", "ENDING"}, "GET READY", Yellow, Colors::Black};
                case Flag::Red: return {"RED FLAG", {"RED", "FLAG"}, "SESSION STOPPED", Color{220, 0, 0}, Colors::White};
                case Flag::Chequered:
                    return {"CHEQUERED FLAG", {"CHEQUERED", "FLAG"}, "", Colors::White, Colors::Black};
                case Flag::None: break;
            }
            return {"", {"", ""}, "", Colors::Black, Colors::Black};
        }

        void drawCheckerboard(IDisplay& display, const int32_t top, const int32_t height, const int32_t square) {
            // By the square: one pixel at a time would use up most of what an app may do for a frame
            display.fillRect(0, static_cast<int16_t>(top), static_cast<int16_t>(display.width()), static_cast<int16_t>(height), Colors::White);
            for (int32_t y = 0; y < height; y += square) {
                for (int32_t x = y / square % 2 == 0 ? square : 0; x < display.width(); x += 2 * square) {
                    display.fillRect(static_cast<int16_t>(x), static_cast<int16_t>(top + y), static_cast<int16_t>(square),
                                     static_cast<int16_t>(std::min(square, height - y)), Colors::Black);
                }
            }
        }

        std::string lapText(const LiveState& state) {
            if (state.currentLap == 0) return "";
            std::string text = "LAP " + std::to_string(state.currentLap);
            if (state.totalLaps > 0) text += "/" + std::to_string(state.totalLaps);
            return text;
        }

        std::string meetingName(const LiveState& state) { return plainCapitals(shortMeetingName(state.meeting)); }

        std::string clockText(const LiveState& state, const uint32_t nowMs) {
            if (!state.hasClock) return "";
            char clock[16];
            formatClock(remainingMs(state, nowMs), clock, sizeof(clock));
            return clock;
        }

        std::string sessionLabel(const LiveState& state) {
            switch (state.kind) {
                case SessionKind::Practice:
                    return state.practiceNumber > 0 ? "FP" + std::to_string(state.practiceNumber) : "FP";
                case SessionKind::Qualifying:
                case SessionKind::SprintQualifying: {
                    // Just "Q" before the first part is known
                    std::string label = state.kind == SessionKind::Qualifying ? "Q" : "SQ";
                    if (state.qualifyingPart > 0) label += std::to_string(state.qualifyingPart);
                    return label;
                }
                default: return "";
            }
        }

        /// The driver's team colour and name in large letters, smaller if it's too long.
        void drawLargeName(IDisplay& display, const int32_t y, const Driver& driver) {
            constexpr int32_t X = 6;
            const bool fits = X + textWidth(driver.lastName, Small, 2) <= display.width();
            display.fillRect(1, static_cast<int16_t>(y - 1), 3, 12, Color::fromHex(driver.teamColor));
            if (fits) drawText(display, X, y, driver.lastName, Colors::White, Small, 2);
            else drawText(display, X, y + 2, driver.lastName, Colors::White);
        }

        /// A line of dots above a footer.
        void drawFooter(IDisplay& display, const std::string_view text, const Color color, const std::string_view right = {}) {
            for (int32_t x = 0; x < display.width(); x += 2) display.setPixel(static_cast<int16_t>(x), StripY, HeadingColor);
            drawText(display, 1, StripY + 2, text, color, Small);
            drawTextRight(display, display.width() - 1, StripY + 2, right, color, Small);
        }

        /// "FRI 17:30", with the date when that's more than a few days away.
        std::string localTime(const int64_t ms, const int64_t nowMs) {
            const tm local = Clock::localTime(ms / 1000);
            char text[24];
            constexpr int64_t SixDaysMs = int64_t{6} * 24 * 3600 * 1000;
            strftime(text, sizeof(text), ms - nowMs > SixDaysMs ? "%a %d %b %H:%M" : "%a %H:%M", &local);
            return plainCapitals(text);
        }

        /// Under the tables between sessions: what comes next.
        void drawNextFooter(IDisplay& display, const Season& season, const int64_t nowMs) {
            const Session* next = nextSession(season, nowMs);
            if (!next) return;
            const std::string when = next->startMs > nowMs ? localTime(next->startMs, nowMs) : "NOW";
            std::string text = "NEXT " + next->name;
            // A long date does not leave room for the name: the date matters more
            if (1 + textWidth(text, Small) + 5 + textWidth(when, Small) >= display.width()) text = "NEXT";
            drawFooter(display, text, TitleColor, when);
        }

        void drawMeeting(IDisplay& display, const Meeting& meeting) {
            const bool flag = drawCountryFlag(display, 1, 11, meeting.country);
            drawText(display, flag ? 13 : 1, 11, meeting.name, TitleColor, Small);
        }

        std::string pageText(const int page, const size_t rows) {
            const int first = page * RowsPerPage + 1;
            return std::to_string(first) + "-" + std::to_string(std::min<int>(first + RowsPerPage - 1, static_cast<int>(rows)));
        }
    }

    void drawRaceTable(IDisplay& display, const LiveState& state, const int page, const bool gapsToLeader) {
        constexpr int32_t GainedX = 45;
        constexpr int32_t GapX = 63;
        constexpr int32_t TyreX = 109;

        const bool grid = isBeforeStart(state);
        drawHeader(display, grid ? "GRID" : isOver(state) ? "FINAL" : "LIVE", lapText(state));
        drawTitle(display, meetingName(state), state.kind == SessionKind::Sprint ? "SPRINT" : "RACE");
        if (state.drivers.empty()) {
            drawTextCentered(display, 36, "WAITING FOR TIMING", HeadingColor, Small);
            return;
        }

        drawText(display, 6, ColumnsY, "P", HeadingColor, Small);
        drawText(display, FlagX, ColumnsY, "DRIVER", HeadingColor, Small);
        if (!grid) {
            drawText(display, GainedX + 3, ColumnsY, "+/-", HeadingColor, Small);
            drawText(display, GapX + 5, ColumnsY, gapsToLeader ? "GAP" : "INT", HeadingColor, Small);
        }
        drawTextRight(display, display.width() - 1, ColumnsY, "TYRE", HeadingColor, Small);

        for (int row = 0; row < RowsPerPage; ++row) {
            const size_t index = page * RowsPerPage + row;
            if (index >= state.drivers.size()) break;
            const Driver& driver = state.drivers[index];
            const int position = static_cast<int>(index) + 1;
            const int32_t y = drawRowStart(display, row, position, driver.teamColor, driver.country);
            drawText(display, NameX, y, driver.code, driver.retired ? HeadingColor : Colors::White, Small);
            if (!grid) {
                if (driver.gridPosition > 0) drawGained(display, GainedX, y, driver.gridPosition - position);
                drawText(display, GapX, y, gapText(driver, position, gapsToLeader, isOver(state)), Colors::White, Small);
            }
            drawTyre(display, TyreX, y, driver.tyre);
            if (driver.tyre) drawTextRight(display, display.width() - 1, y, std::to_string(driver.tyreLaps), Colors::White, Small);
        }
    }

    void drawTimesTable(IDisplay& display, const LiveState& state, const int page, const uint32_t nowMs) {
        constexpr int32_t TimeX = 45;
        constexpr int32_t GapRight = 119;
        constexpr int32_t TyreX = 123;

        drawHeader(display, sessionLabel(state), clockText(state, nowMs));
        const char* note = state.kind == SessionKind::Practice     ? "PRACTICE"
                           : state.kind == SessionKind::Qualifying ? "QUALIFYING"
                                                                   : "SPRINT QUALI";
        drawTitle(display, meetingName(state), note);
        if (state.drivers.empty()) {
            drawTextCentered(display, 36, "NO LAPS YET", HeadingColor, Small);
            return;
        }

        drawText(display, 6, ColumnsY, "P", HeadingColor, Small);
        drawText(display, FlagX, ColumnsY, "DRIVER", HeadingColor, Small);
        drawText(display, TimeX + 5, ColumnsY, "BEST", HeadingColor, Small);
        drawTextRight(display, GapRight, ColumnsY, "GAP", HeadingColor, Small);

        const int32_t best = gapMs(state.drivers.front().bestLap);
        for (int row = 0; row < RowsPerPage; ++row) {
            const size_t index = page * RowsPerPage + row;
            if (index >= state.drivers.size()) break;
            const Driver& driver = state.drivers[index];
            const int32_t y = drawRowStart(display, row, static_cast<int>(index) + 1, driver.teamColor, driver.country);
            drawText(display, NameX, y, driver.code, Colors::White, Small);

            const int32_t lap = gapMs(driver.bestLap);
            drawText(display, TimeX, y, lap < 0 ? "--" : driver.bestLap, lap < 0 ? HeadingColor : Colors::White, Small);
            if (index > 0 && lap >= best && best >= 0) {
                char gap[16];
                snprintf(gap, sizeof(gap), "+%d.%03d", static_cast<int>((lap - best) / 1000), static_cast<int>((lap - best) % 1000));
                drawTextRight(display, GapRight, y, gap, TitleColor, Small);
            }
            drawTyre(display, TyreX, y, driver.tyre);
        }
    }

    void drawPlainSession(IDisplay& display, const LiveState& state, const uint32_t nowMs) {
        drawHeader(display, "SESSION", "");
        drawTitle(display, meetingName(state), "");
        const std::string clock = clockText(state, nowMs);
        drawTextCentered(display, 26, clock, Colors::White, Fonts::Font5x7, clock.size() > 5 ? 2 : 3);
    }

    void drawFlagStrip(IDisplay& display, const Flag flag) {
        const FlagStyle style = styleFor(flag);
        const int32_t textY = StripY + 1;
        if (flag == Flag::Chequered) {
            drawCheckerboard(display, StripY, StripHeight, 2);
            const int32_t plateWidth = textWidth(style.strip, Small) + 6;
            display.fillRect(static_cast<int16_t>((display.width() - plateWidth) / 2), StripY,
                             static_cast<int16_t>(plateWidth), StripHeight, Colors::Black);
            drawTextCentered(display, textY, style.strip, Colors::White, Small);
            return;
        }
        display.fillRect(0, StripY, static_cast<int16_t>(display.width()), StripHeight, style.background);
        drawTextCentered(display, textY, style.strip, style.foreground, Small);
    }

    /// Black with the red pit exit light on the left, so it can't be mistaken for a red flag.
    void drawPitStrip(IDisplay& display, const PitLane pit) {
        const char* text = pit == PitLane::Closed        ? "PIT LANE CLOSED"
                           : pit == PitLane::EntryClosed ? "PIT ENTRY CLOSED"
                                                         : "PIT EXIT CLOSED";
        display.fillRect(0, StripY, static_cast<int16_t>(display.width()), StripHeight, Colors::Black);
        display.fillRect(0, StripY, static_cast<int16_t>(display.width()), 1, PitLightColor);
        fillCircle(display, 5, StripY + 4, 2, PitLightColor);
        drawTextCentered(display, StripY + 2, text, Colors::White, Small);
    }

    void drawBattleStrip(IDisplay& display, const RaceEvent& battle) {
        drawFooter(display, "BATTLE " + battle.ahead.code + " " + battle.behind.code, Color{255, 170, 0}, battle.behind.interval);
    }

    void drawFlagAlert(IDisplay& display, const Flag flag, const LiveState& state) {
        const FlagStyle style = styleFor(flag);
        display.fill(style.background);
        if (style.lines[1][0] == '\0') {
            drawTextCentered(display, 14, style.lines[0], style.foreground, Fonts::Font5x7, 3);
        } else {
            drawTextCentered(display, 6, style.lines[0], style.foreground, Fonts::Font5x7, 2);
            drawTextCentered(display, 23, style.lines[1], style.foreground, Fonts::Font5x7, 2);
        }
        drawTextCentered(display, 42, style.meaning, style.foreground, Small);
        if (isRace(state.kind)) drawTextCentered(display, 53, lapText(state), style.foreground);
    }

    void drawFinish(IDisplay& display, const LiveState& state) {
        if (state.drivers.empty()) return;
        constexpr int32_t ChequersHeight = 4;
        drawHeader(display, "FINISH", state.kind == SessionKind::Sprint ? "SPRINT" : "RACE", Colors::White);
        drawCheckerboard(display, HeaderLineY + 1, ChequersHeight, 2);
        drawLargeName(display, 18, state.drivers.front());
        drawTextCentered(display, 34, "WINNER", GainedColor, Fonts::Font5x7, 2);
        drawCheckerboard(display, StripY - ChequersHeight - 1, ChequersHeight, 2);
        drawText(display, 1, StripY + 1, meetingName(state), TitleColor, Small);
    }

    void drawEvent(IDisplay& display, const RaceEvent& event) {
        const std::string position = "P" + std::to_string(event.position);
        if (event.kind == RaceEvent::Kind::Overtake) {
            drawHeader(display, "OVERTAKE", "", EventColor);
            drawLargeName(display, 15, event.ahead);
            const int32_t end = drawText(display, 6, 34, "->", GainedColor, Fonts::Font5x7, 2);
            const int32_t flagX = drawText(display, end + 4, 34, position, GainedColor, Fonts::Font5x7, 2);
            drawCountryFlag(display, flagX + 6, 36, event.ahead.country, 2);
            drawFooter(display, "PASSED " + event.behind.lastName, Colors::White);
        } else {
            drawHeader(display, "BATTLE", "FOR " + position);
            drawLargeName(display, 16, event.ahead);
            drawLargeName(display, 36, event.behind);
            drawFooter(display, "GAP", TitleColor, event.behind.interval);
        }
    }

    void drawCountdown(IDisplay& display, const Season& season, const Session& next, const int64_t nowMs) {
        const bool known = season.meeting.key == next.meetingKey;
        const bool started = next.startMs <= nowMs;
        drawHeader(display, started ? "ON TRACK" : "NEXT", next.name);
        if (known) drawMeeting(display, season.meeting);
        if (started) {
            drawTextCentered(display, 24, "LIVE NOW", GainedColor, Fonts::Font5x7, 2);
            drawTextCentered(display, 45, "OPEN IT IN MULTIVIEWER", Colors::White, Small);
            return;
        }

        const int64_t seconds = (next.startMs - nowMs + 999) / 1000;
        const struct { int value; const char* unit; } parts[] = {
            {static_cast<int>(seconds / 86400), "DAYS"},
            {static_cast<int>(seconds / 3600 % 24), "HRS"},
            {static_cast<int>(seconds / 60 % 60), "MIN"},
            {static_cast<int>(seconds % 60), "SEC"},
        };
        int32_t center = 17;
        for (const auto& part : parts) {
            char value[12];
            snprintf(value, sizeof(value), "%02d", part.value);
            drawText(display, center - textWidth(value, Fonts::Font5x7, 2) / 2, 23, value, Colors::White, Fonts::Font5x7, 2);
            drawText(display, center - textWidth(part.unit, Small) / 2, 41, part.unit, HeadingColor, Small);
            center += 32;
        }

        char weather[24] = "";
        if (season.forecast.sessionStartMs == next.startMs) {
            const auto degrees = static_cast<int>(lroundf(season.forecast.temperature));
            if (season.forecast.rainChance >= 30) snprintf(weather, sizeof(weather), "%dC RAIN %d%%", degrees, season.forecast.rainChance);
            else snprintf(weather, sizeof(weather), "%dC DRY", degrees);
        }
        drawFooter(display, localTime(next.startMs, nowMs), TitleColor, weather);
    }

    void drawTrack(IDisplay& display, const Circuit& track, const Season& season, const int64_t nowMs) {
        drawHeader(display, "TRACK", track.name);
        drawMeeting(display, season.meeting);

        int32_t top = RowsY - 2;
        const auto drawFact = [&](const std::string& label, const std::string& value) {
            if ((top - RowsY + 2) / RowHeight % 2 == 0) {
                display.fillRect(0, static_cast<int16_t>(top), static_cast<int16_t>(display.width()), RowHeight, RowColor);
            }
            drawText(display, 1, top + 1, label, Colors::White, Small);
            drawTextRight(display, display.width() - 1, top + 1, value, Colors::White, Small);
            top += RowHeight;
        };
        drawFact("LENGTH", std::string(track.length) + " KM");
        drawFact("LAPS", std::to_string(track.laps));
        drawFact("LAP RECORD", track.record);
        drawFact("RECORD BY", std::string(track.recordBy) + " " + std::to_string(track.recordYear));
        const TrackWinner& winner = season.trackWinner;
        if (winner.meetingKey == season.meeting.key && !winner.name.empty()) {
            drawFact(std::to_string(winner.year) + " WINNER", winner.name);
        }
        drawNextFooter(display, season, nowMs);
    }

    void drawStandings(IDisplay& display, const char* title, const Standings& standings, const int page,
                       const Season& season, const int64_t nowMs) {
        constexpr int32_t ArrowX = 78;
        constexpr int32_t GapRight = 107;

        drawHeader(display, title, pageText(page, standings.rows.size()));
        drawTitle(display, std::to_string(standings.season) + " STANDINGS", "ROUND " + std::to_string(standings.round));
        const bool teams = standings.rows.front().country.empty();
        drawText(display, 6, ColumnsY, "P", HeadingColor, Small);
        drawText(display, FlagX, ColumnsY, teams ? "TEAM" : "DRIVER", HeadingColor, Small);
        drawTextRight(display, GapRight, ColumnsY, "GAP", HeadingColor, Small);
        drawTextRight(display, display.width() - 1, ColumnsY, "PTS", HeadingColor, Small);

        for (int row = 0; row < RowsPerPage; ++row) {
            const size_t index = page * RowsPerPage + row;
            if (index >= standings.rows.size()) break;
            const Standing& standing = standings.rows[index];
            const int32_t y = drawRowStart(display, row, static_cast<int>(index) + 1, standing.teamColor, standing.country);
            // Names longer than the column are cut
            const int32_t nameX = teams ? FlagX : NameX;
            const size_t fitting = (ArrowX - nameX) / Small.advance();
            drawText(display, nameX, y, std::string_view(standing.name).substr(0, fitting), Colors::White, Small);
            drawArrow(display, ArrowX, y, standing.moved);
            if (index > 0) {
                char gap[16];
                snprintf(gap, sizeof(gap), "-%g", standings.rows.front().pointsValue - standing.pointsValue);
                drawTextRight(display, GapRight, y, gap, HeadingColor, Small);
            }
            drawTextRight(display, display.width() - 1, y, standing.points, Colors::White, Small);
        }
        drawNextFooter(display, season, nowMs);
    }

    void drawResult(IDisplay& display, const int page, const Season& season, const int64_t nowMs) {
        constexpr int32_t GainedX = 45;
        constexpr int32_t GapX = 63;
        const RaceResult& result = season.lastRace;

        drawHeader(display, "RESULT", pageText(page, result.rows.size()));
        drawTitle(display, result.race, "RACE");
        drawText(display, 6, ColumnsY, "P", HeadingColor, Small);
        drawText(display, FlagX, ColumnsY, "DRIVER", HeadingColor, Small);
        drawText(display, GainedX + 3, ColumnsY, "+/-", HeadingColor, Small);
        drawText(display, GapX + 5, ColumnsY, "GAP", HeadingColor, Small);
        drawTextRight(display, display.width() - 1, ColumnsY, "PTS", HeadingColor, Small);

        for (int row = 0; row < RowsPerPage; ++row) {
            const size_t index = page * RowsPerPage + row;
            if (index >= result.rows.size()) break;
            const ResultRow& driver = result.rows[index];
            const int position = static_cast<int>(index) + 1;
            const int32_t y = drawRowStart(display, row, position, driver.teamColor, driver.country);
            drawText(display, NameX, y, driver.code, Colors::White, Small);
            if (driver.gridPosition > 0) drawGained(display, GainedX, y, driver.gridPosition - position);
            drawText(display, GapX, y, driver.gap, Colors::White, Small);
            drawTextRight(display, display.width() - 1, y, driver.points, Colors::White, Small);
        }
        drawNextFooter(display, season, nowMs);
    }
}
