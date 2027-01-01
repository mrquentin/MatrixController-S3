#pragma once

#ifndef _APP_h
#define _APP_h

#include <cstdint>
#include "apps/AppSettings.h"
#include "display/IDisplay.h"

/// A small program that owns the matrix while it is the active app (clock, weather, F1...).
/// AppManager keeps its settings and switches between apps. Most are packages of their own, see apps/README.md.
///
/// Nothing here may block, and no two methods ever run at the same time. To fetch data, use a PeriodicJob
/// that is enabled in activate() and disabled in deactivate(), and let render() show the latest result.
class App {
public:
    virtual ~App() = default;

    /// Stable identifier used in the API and in the saved config ("clock", "f1"). Never change it,
    /// or saved settings are lost.
    [[nodiscard]] virtual const char* id() const = 0;
    /// Name shown in the web UI.
    [[nodiscard]] virtual const char* name() const = 0;

    /// Declares the app's settings, see AppSettings. Called to describe, save and change them, so
    /// react to a change by comparing with the values before. Leave empty for an app without settings.
    virtual void settings(AppSettings& settings) {}

    /// Called when the app becomes the active one, and when it stops being active.
    virtual void activate() {}
    virtual void deactivate() {}

    /// Draws one frame. The frame is already cleared and is presented afterwards.
    virtual void render(IDisplay& display, uint32_t nowMs) = 0;
};

#endif
