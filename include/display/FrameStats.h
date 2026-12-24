#pragma once

#ifndef _FRAMESTATS_h
#define _FRAMESTATS_h

#include <atomic>
#include <cstdint>

/// How smoothly loop() draws: frames per second, and the longest time from one frame to the next.
/// That time includes everything loop() does in between, so it also shows what holds a frame up.
///
/// Call frame() from the loop task; read() is safe from any task.
class FrameStats {
public:
    /// Figures cover the last complete stretch of this length
    static constexpr uint32_t WindowMs = 5000;

    struct Figures {
        /// 0 until the first window is complete, and while no frames are drawn
        float framesPerSecond;
        uint32_t slowestMs;
    };

    /// Counts a frame that starts now (millis()).
    void frame(uint32_t now);
    /// Another screen is shown, such as an update's: the time until the next frame() isn't a slow frame.
    void pause();
    [[nodiscard]] Figures read(uint32_t now) const;

private:
    bool _started = false;
    uint32_t _windowStartMs = 0;
    uint32_t _windowFrames = 0;
    uint32_t _windowSlowestMs = 0;

    std::atomic<uint32_t> _lastFrameMs{0};
    // Of the last complete window
    std::atomic<Figures> _figures{Figures{0, 0}};
};

#endif
