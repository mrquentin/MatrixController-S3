#include "display/FrameStats.h"

#include <algorithm>

void FrameStats::frame(const uint32_t now) {
    // Differences of millis() stay right when it starts over at 0, after 49 days
    const uint32_t sinceLast = now - _lastFrameMs;
    _lastFrameMs = now;

    if (!_started) {
        _started = true;
        _windowStartMs = now;
        _windowFrames = 0;
        _windowSlowestMs = 0;
        return;
    }

    ++_windowFrames;
    _windowSlowestMs = std::max(_windowSlowestMs, sinceLast);
    const uint32_t elapsed = now - _windowStartMs;
    if (elapsed < WindowMs) return;

    _figures = Figures{static_cast<float>(_windowFrames) * 1000.0f / static_cast<float>(elapsed), _windowSlowestMs};
    _windowStartMs = now;
    _windowFrames = 0;
    _windowSlowestMs = 0;
}

void FrameStats::pause() {
    _started = false;
    _figures = Figures{0, 0};
}

FrameStats::Figures FrameStats::read(const uint32_t now) const {
    // Signed: a frame on the other core may be a moment newer than now
    if (static_cast<int32_t>(now - _lastFrameMs) > static_cast<int32_t>(WindowMs)) return {0, 0};
    return _figures;
}
