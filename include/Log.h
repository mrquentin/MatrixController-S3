#pragma once

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <string>

/// Debug output. The last of it is kept for the web UI (see DiagnosticsRoutes), and a little over a restart too. It
/// also goes to USB, switched by the "debug" setting in config.json: on until the config is read, so the boot
/// shows up either way.
///
/// Anyone on the network can read it, so never log a password.
namespace Log {
    /// Call before anything is logged, or it's only sent to USB.
    void begin();
    void setEnabled(bool enabled);
    void printf(const char* format, ...) __attribute__((format(printf, 1, 2)));

    /// Up to maxLength bytes from a position in the log on, see LogRing::read().
    std::string read(uint32_t& from, size_t maxLength);
    /// Another number for every start of the board
    uint32_t bootId();
    /// The last lines from before the restart, for as long as nobody asked. Empty after a power cut.
    std::string beforeRestart(size_t maxLength);
}

#define LOGF(...) Log::printf(__VA_ARGS__)
