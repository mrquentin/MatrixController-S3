#include "display/FrameStats.h"

#include <algorithm>

void FrameStats::frame(const uint32_t now) {
    // Differences of millis() stay right when it starts over at 0, after 49 days
    const uint32_t sinceLast = now - _lastFrameMs;
    _lastFrameMs = now;

    // A gap this long is another screen being shown, not a slow frame: measure from here again
    if (!_started || sinceLast > WindowMs) {
        _started = true;
        _windowStartMs = now;
        _windowFrames = 0;
        _windowSlowestMs = 0;
        _framesPerSecond = 0;
        _slowestMs = 0;
        return;
    }

    ++_windowFrames;
    _windowSlowestMs = std::max(_windowSlowestMs, sinceLast);
    const uint32_t elapsed = now - _windowStartMs;
    if (elapsed < WindowMs) return;

    _framesPerSecond = static_cast<float>(_windowFrames) * 1000.0f / static_cast<float>(elapsed);
    _slowestMs = _windowSlowestMs;
    _windowStartMs = now;
    _windowFrames = 0;
    _windowSlowestMs = 0;
}

FrameStats::Figures FrameStats::read(const uint32_t now) const {
    // Signed: a frame on the other core may be a moment newer than now
    if (static_cast<int32_t>(now - _lastFrameMs) > static_cast<int32_t>(WindowMs)) return {0, 0};
    return {_framesPerSecond, _slowestMs};
}
