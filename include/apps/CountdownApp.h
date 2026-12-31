#pragma once

#ifndef _COUNTDOWNAPP_h
#define _COUNTDOWNAPP_h

#include <ctime>
#include <string>
#include "apps/App.h"

/// Counts down to the next New Year, or to a date and time of choice. The last 10 seconds fill the
/// panel, then fireworks go off around a message.
///
/// Everything drawn follows from the wall clock alone, so a restart or a switch to another app and
/// back, even during the last seconds, carries on at the right moment.
class CountdownApp final : public App {
public:
    [[nodiscard]] const char* id() const override { return "countdown"; }
    [[nodiscard]] const char* name() const override { return "Countdown"; }

    void settings(AppSettings& settings) override;

    void render(IDisplay& display, uint32_t nowMs) override;

private:
    /// The local time to count down to: the chosen one, or the New Year that's next or being celebrated.
    [[nodiscard]] tm target(int64_t nowMs) const;

    void drawWaiting(IDisplay& display, int32_t secondsLeft, const tm& target) const;
    void drawFinalSeconds(IDisplay& display, int32_t msLeft) const;
    void drawCelebration(IDisplay& display, int64_t msSince, const tm& target) const;

    // "YYYY-MM-DD HH:MM" in local time, or empty for New Year. Never anything else
    std::string _target;
    std::string _message = "Happy New Year!";
    Color _color = Color::fromHex(0xFFC020);
};

#endif
