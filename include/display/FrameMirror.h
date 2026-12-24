#pragma once

#ifndef _FRAMEMIRROR_h
#define _FRAMEMIRROR_h

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include "display/Color.h"
#include "display/DisplayConfig.h"

/// A copy of what the panel shows, for the web UI's live view.
///
/// The panel driver keeps pixels as brightness-corrected bit planes and can't give them back, so while
/// somebody watches, the display draws every pixel here too. Unwatched, no memory is held and drawing
/// only pays for a null check.
///
/// The loop task draws and calls present(), like on the display itself. Any task may call request().
/// Frames don't tear: a frame is only handed out once it's complete, and isn't drawn on again until
/// everyone reading it has let go of it.
class FrameMirror {
public:
    /// Sent to the browser exactly as it lies in memory: the size (little-endian), then the pixels row
    /// by row from the top left. See decodeFrame in ui/src/lib/mirror.ts
    struct Frame {
        uint16_t width = PanelWidth;
        uint16_t height = PanelHeight;
        Color pixels[PanelWidth * PanelHeight];
    };
    static_assert(sizeof(Frame) == 4 + PanelWidth * PanelHeight * 3, "The browser expects no padding");

    /// Frames being sent at the same time. Each needs about 10 KB of internal memory for the network
    /// on top of the frame itself, so further viewers are asked to try again.
    static constexpr int MaxSending = 3;
    /// Watching ends, and the memory is given back, this long after the last request
    static constexpr uint32_t WatchedForMs = 3000;
    /// Frames come many times a second. One this old means that drawing is stuck, and would pass for live
    static constexpr uint32_t StaleAfterMs = 1000;

    /// Returns memory that free() takes back, or nullptr
    using Allocate = void* (*)(size_t bytes);
    explicit FrameMirror(const Allocate allocate) : _allocate(allocate) {}

    /// Same as the display's drawing calls, but the coordinates must lie on the panel
    void setPixel(const int32_t x, const int32_t y, const Color color) {
        if (_drawing) _drawing->pixels[y * PanelWidth + x] = color;
    }
    void fill(const Color color) { fillRect(0, 0, PanelWidth, PanelHeight, color); }
    /// Fills [x0, x1) x [y0, y1)
    void fillRect(const int32_t x0, const int32_t y0, const int32_t x1, const int32_t y1, const Color color) {
        if (!_drawing) return;
        for (int32_t y = y0; y < y1; ++y) std::fill_n(_drawing->pixels + y * PanelWidth + x0, x1 - x0, color);
    }

    /// Hands the finished frame out to viewers. The next one is drawn into another buffer, which still
    /// holds an older frame: like on the display, every screen redraws the whole frame.
    void present(uint32_t now);

    struct Answer {
        /// The latest complete frame. Stays unchanged for as long as it's held
        std::shared_ptr<const Frame> frame;
        /// Why there is no frame, for the viewer
        const char* problem = nullptr;
    };
    /// Asks for the latest frame, which also starts the mirror or keeps it running. The first
    /// request finds none yet: frames are only copied from then on.
    Answer request(uint32_t now);

private:
    [[nodiscard]] std::shared_ptr<Frame> allocate() const;

    const Allocate _allocate;
    // Only used by the loop task
    std::shared_ptr<Frame> _drawing;

    std::atomic<bool> _watched{false};
    std::atomic<bool> _outOfMemory{false};
    std::atomic<int> _sending{0};

    // Guards the rest
    std::mutex _mutex;
    std::shared_ptr<Frame> _latest;
    uint32_t _latestMs = 0;
    uint32_t _lastRequestMs = 0;
};

#endif
