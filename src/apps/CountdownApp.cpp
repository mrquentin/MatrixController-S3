#include "apps/CountdownApp.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <string_view>
#include "SystemClock.h"
#include "display/Shapes.h"
#include "display/Text.h"

namespace {
    constexpr uint16_t MaxTargetLength = 16;   // "YYYY-MM-DD HH:MM"
    constexpr uint16_t MaxMessageLength = 21;  // as wide as the panel

    constexpr int32_t FinalMs = 10'000;
    constexpr int64_t CelebrationMs = 60 * 60 * 1000;
    constexpr int32_t FlashMs = 600;
    // Below full white, which would ask everything of the power supply at once, right at midnight
    constexpr int32_t FlashPeak = 160;

    constexpr int32_t TitleY = 6;
    constexpr int32_t DaysY = 22;
    constexpr int32_t DaysTimeY = 45;

    // The last 10 seconds
    constexpr uint8_t FinalScale = 8;
    constexpr int32_t ZoomMs = 200;
    constexpr int32_t RingMs = 700;
    constexpr int32_t RingDelayMs = 120;
    constexpr int32_t RingRadius = 74;  // past the corners

    // Fireworks: each shell rises, bursts, fades and is followed by the next one
    constexpr uint32_t Shells = 5;
    constexpr uint32_t ShellMs = 2000;
    constexpr uint32_t RiseMs = 500;
    constexpr int32_t Sparks = 24;
    constexpr Color ShellColors[] = {
        Color::fromHex(0xFF3040), Color::fromHex(0xFFC020), Color::fromHex(0x40FF60),
        Color::fromHex(0x30C0FF), Color::fromHex(0xC060FF), Color::fromHex(0xFF60C0),
    };

    int64_t toEpochMs(tm local) {
        local.tm_isdst = -1;  // let mktime() find out
        return static_cast<int64_t>(mktime(&local)) * 1000;
    }

    tm newYear(const int yearsSince1900) {
        tm local{};
        local.tm_year = yearsSince1900;
        local.tm_mday = 1;
        return local;
    }

    bool parseTarget(const std::string& text, tm& local) {
        int year, month, day, hour, minute, length = 0;
        if (sscanf(text.c_str(), "%4d-%2d-%2d %2d:%2d%n", &year, &month, &day, &hour, &minute, &length) != 5) return false;
        if (static_cast<size_t>(length) != text.size()) return false;
        // The board's time_t ends in January 2038
        if (year < 2024 || year > 2037 || month < 1 || month > 12 || hour < 0 || hour > 23 || minute < 0 || minute > 59) {
            return false;
        }
        constexpr int MonthDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        const int days = MonthDays[month - 1] + (month == 2 && year % 4 == 0);
        if (day < 1 || day > days) return false;

        local = {};
        local.tm_year = year - 1900;
        local.tm_mon = month - 1;
        local.tm_mday = day;
        local.tm_hour = hour;
        local.tm_min = minute;
        return true;
    }

    bool isNewYear(const tm& local) {
        return local.tm_mon == 0 && local.tm_mday == 1 && local.tm_hour == 0 && local.tm_min == 0;
    }

    /// 255 at the start of a duration, 0 from its end on
    uint8_t fadeOut(const int32_t ms, const int32_t durationMs) {
        return static_cast<uint8_t>(255 - std::clamp(ms, int32_t{0}, durationMs) * 255 / durationMs);
    }

    void plot(IDisplay& display, const float x, const float y, const Color color, const int16_t size = 1) {
        display.fillRect(static_cast<int16_t>(lroundf(x)), static_cast<int16_t>(lroundf(y)), size, size, color);
    }

    /// Text that stays readable on top of fireworks
    void drawOutlined(IDisplay& display, const int32_t y, const std::string_view text, const Color color,
                      const uint8_t scale) {
        const int32_t x = (static_cast<int32_t>(display.width()) - textWidth(text, Fonts::Font5x7, scale)) / 2;
        for (int32_t dy = -1; dy <= 1; ++dy) {
            for (int32_t dx = -1; dx <= 1; ++dx) {
                if (dx || dy) drawText(display, x + dx, y + dy, text, Colors::Black, Fonts::Font5x7, scale);
            }
        }
        drawText(display, x, y, text, color, Fonts::Font5x7, scale);
    }

    /// What's left of the last 10 seconds, as a frame around the panel that empties clockwise from the top left
    void drawBorder(IDisplay& display, const int32_t msLeft, const Color color) {
        const int32_t right = display.width() - 1;
        const int32_t bottom = display.height() - 1;
        const int32_t length = 2 * (right + bottom);
        for (int32_t i = length - length * msLeft / FinalMs; i < length; ++i) {
            int32_t x = 0;
            int32_t y = 0;
            if (i < right) {
                x = i;
            } else if (i < right + bottom) {
                x = right;
                y = i - right;
            } else if (i < 2 * right + bottom) {
                x = 2 * right + bottom - i;
                y = bottom;
            } else {
                y = length - i;
            }
            display.setPixel(static_cast<int16_t>(x), static_cast<int16_t>(y), color);
        }
    }

    /// Spreads consecutive numbers over the whole range, for places and colours that look random
    uint32_t scramble(uint32_t n) {
        n = (n ^ (n >> 16)) * 0x45D9F3B;
        n = (n ^ (n >> 16)) * 0x45D9F3B;
        return n ^ (n >> 16);
    }

    void drawShell(IDisplay& display, const uint32_t number, const uint32_t ageMs) {
        const uint32_t random = scramble(number + 1);
        const auto x = static_cast<float>(10 + random % (display.width() - 20));
        const auto y = static_cast<float>(8 + (random >> 8) % (display.height() / 2));
        const Color color = ShellColors[(random >> 16) % std::size(ShellColors)];

        if (ageMs < RiseMs) {
            const float left = 1.0f - static_cast<float>(ageMs) / RiseMs;
            const float height = y + (display.height() - y) * left * left;
            for (int32_t i = 0; i < 4; ++i) plot(display, x, height + i, Colors::Orange.scaled(255 - i * 70));
            return;
        }

        const float progress = static_cast<float>(ageMs - RiseMs) / (ShellMs - RiseMs);
        const float slowing = 1.0f - (1.0f - progress) * (1.0f - progress);
        const float radius = (16 + (random >> 24) % 11) * slowing;
        const float fall = 10 * progress * progress;
        // White hot at first
        const Color hot = Color::lerp(Colors::White, color, static_cast<uint8_t>(std::min(progress * 4, 1.0f) * 255));
        const Color spark = hot.scaled(static_cast<uint8_t>(std::min((1.0f - progress) * 2, 1.0f) * 255));
        const int16_t size = progress < 0.6f ? 2 : 1;
        for (int32_t i = 0; i < Sparks; ++i) {
            const float angle = static_cast<float>(i) * 6.2831853f / Sparks;
            const float dx = cosf(angle);
            const float dy = sinf(angle);
            const float reach = i % 2 ? radius : radius * 0.6f;
            plot(display, x + dx * reach * 0.8f, y + dy * reach * 0.8f + fall, spark.scaled(100));
            plot(display, x + dx * reach, y + dy * reach + fall, spark, size);
        }
    }
}

void CountdownApp::settings(AppSettings& settings) {
    const std::string before = _target;
    settings.text("target", "Date as YYYY-MM-DD HH:MM (empty: New Year)", _target, MaxTargetLength);
    tm parsed;
    if (!_target.empty() && !parseTarget(_target, parsed)) _target = before;

    settings.text("message", "Message at zero", _message, MaxMessageLength);
    settings.color("color", "Color", _color);
}

void CountdownApp::render(IDisplay& display, uint32_t) {
    const int64_t now = SystemClock::epochMs();
    if (now == 0) {  // not synced yet
        drawLines(display, {{"Syncing time...", _color}});
        return;
    }

    const tm at = target(now);
    const int64_t left = toEpochMs(at) - now;
    if (left <= 0) {
        drawCelebration(display, -left, at);
    } else if (left <= FinalMs) {
        drawFinalSeconds(display, static_cast<int32_t>(left));
    } else {
        // Rounded up, so that zero is reached exactly on time
        drawWaiting(display, static_cast<int32_t>((left + 999) / 1000), at);
    }
}

tm CountdownApp::target(const int64_t nowMs) const {
    tm local{};
    if (parseTarget(_target, local)) {
        // Summer time can skip the chosen time: show the one that it really counts down to
        local.tm_isdst = -1;
        const time_t chosen = mktime(&local);
        localtime_r(&chosen, &local);
        return local;
    }

    const auto now = static_cast<time_t>(nowMs / 1000);
    localtime_r(&now, &local);
    const tm current = newYear(local.tm_year);
    return nowMs - toEpochMs(current) < CelebrationMs ? current : newYear(local.tm_year + 1);
}

void CountdownApp::drawWaiting(IDisplay& display, const int32_t secondsLeft, const tm& target) const {
    char text[24];
    strftime(text, sizeof(text), isNewYear(target) ? "NEW YEAR %Y" : "Until %d %b %H:%M", &target);
    drawTextCentered(display, TitleY, text, Colors::Silver);

    const int days = secondsLeft / 86400;
    const int hours = secondsLeft / 3600 % 24;
    const int minutes = secondsLeft / 60 % 60;
    const int seconds = secondsLeft % 60;

    if (days > 0) {
        snprintf(text, sizeof(text), days == 1 ? "%d DAY" : "%d DAYS", days);
        drawTextCentered(display, DaysY, text, _color, Fonts::Font5x7, 2);
        snprintf(text, sizeof(text), "%02d:%02d:%02d", hours, minutes, seconds);
        drawTextCentered(display, DaysTimeY, text, Colors::White);
        return;
    }

    // Bigger as the time gets shorter
    uint8_t scale = 2;
    if (hours > 0) {
        snprintf(text, sizeof(text), "%02d:%02d:%02d", hours, minutes, seconds);
    } else if (minutes > 0) {
        scale = 4;
        snprintf(text, sizeof(text), "%d:%02d", minutes, seconds);
        if (minutes >= 10) scale = 3;
    } else {
        scale = 5;
        snprintf(text, sizeof(text), "%d", seconds);
    }
    const int32_t top = TitleY + textHeight();
    const int32_t y = top + (display.height() - top - textHeight(Fonts::Font5x7, scale)) / 2;
    drawTextCentered(display, y, text, _color, Fonts::Font5x7, scale);
}

void CountdownApp::drawFinalSeconds(IDisplay& display, const int32_t msLeft) const {
    const int32_t number = (msLeft + 999) / 1000;
    const int32_t age = number * 1000 - msLeft;  // of this number, 0 to 999
    // From the chosen colour to red
    const Color color = Color::lerp(Colors::Red, _color, static_cast<uint8_t>((number - 1) * 255 / 9));

    // Shock waves from the middle as the number lands, more of them for the last three
    const int32_t cx = display.width() / 2;
    const int32_t cy = display.height() / 2;
    const int32_t rings = number <= 3 ? 3 : 1;
    for (int32_t i = 0; i < rings; ++i) {
        const int32_t ringAge = age - i * RingDelayMs;
        if (ringAge < 0 || ringAge >= RingMs) continue;
        const int32_t radius = ringAge * RingRadius / RingMs;
        const Color ring = color.scaled(fadeOut(ringAge, RingMs));
        drawCircle(display, cx, cy, radius, ring);
        drawCircle(display, cx, cy, radius - 1, ring);
    }
    drawBorder(display, msLeft, color);

    // The number grows into place in white, then glows down until the next one
    const auto scale = static_cast<uint8_t>(age < ZoomMs ? 2 + age * (FinalScale - 2) / ZoomMs : FinalScale);
    const Color glow = Color::lerp(color, Colors::White, fadeOut(age, 2 * ZoomMs));
    char text[4];
    snprintf(text, sizeof(text), "%d", static_cast<int>(number));
    const int32_t y = (display.height() - textHeight(Fonts::Font5x7, scale)) / 2;
    drawTextCentered(display, y, text, glow.scaled(static_cast<uint8_t>(255 - age * 100 / 1000)), Fonts::Font5x7, scale);
}

void CountdownApp::drawCelebration(IDisplay& display, const int64_t msSince, const tm& target) const {
    if (msSince < CelebrationMs) {
        const auto ms = static_cast<uint32_t>(msSince);
        // A flash of light first
        if (ms < FlashMs) {
            const int32_t brightness = fadeOut(static_cast<int32_t>(ms), FlashMs) * FlashPeak / 255;
            display.fill(Colors::White.scaled(static_cast<uint8_t>(brightness)));
        }
        for (uint32_t i = 0; i < Shells; ++i) {
            const uint32_t start = i * ShellMs / Shells;
            if (ms < start) break;
            const uint32_t time = ms - start;
            drawShell(display, time / ShellMs * Shells + i, time % ShellMs);
        }
    }

    const uint8_t scale = textWidth(_message, Fonts::Font5x7, 2) <= display.width() ? 2 : 1;
    const int32_t height = textHeight(Fonts::Font5x7, scale);
    if (!isNewYear(target)) {
        drawOutlined(display, (display.height() - height) / 2, _message, _color, scale);
        return;
    }

    constexpr uint8_t YearScale = 3;
    constexpr int32_t Gap = 7;
    char year[8];
    strftime(year, sizeof(year), "%Y", &target);
    const int32_t top = (display.height() - height - Gap - textHeight(Fonts::Font5x7, YearScale)) / 2;
    drawOutlined(display, top, _message, Colors::White, scale);
    drawOutlined(display, top + height + Gap, year, _color, YearScale);
}
