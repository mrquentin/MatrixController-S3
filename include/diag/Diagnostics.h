#pragma once

#ifndef _DIAGNOSTICS_h
#define _DIAGNOSTICS_h

#include <cstdint>
#include <string>
#include <ArduinoJson.h>

/// Finds out from afar why a board restarts: notes how it is while it runs, and keeps a history of its restarts
/// with what came before each of them.
namespace Diagnostics {
    /// Adds the restart that just happened to the history. Call once, after Storage::begin().
    void begin();
    /// From loop(), with the app that is on the panel.
    void update(uint32_t nowMs, const std::string& activeApp);
    /// Why the firmware restarts itself, right before it does.
    void noteRestart(const std::string& why);

    /// The restarts, newest first, see ResetHistory. Doesn't change after begin().
    JsonArrayConst resets();
}

#endif
