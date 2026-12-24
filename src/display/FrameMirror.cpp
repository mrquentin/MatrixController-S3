#include "display/FrameMirror.h"

#include <cstdlib>
#include <new>

namespace {
    constexpr auto NoMemory = "Not enough memory for the live view";
}

void FrameMirror::present(const uint32_t now) {
    if (!_watched) return;
    {
        std::lock_guard lock(_mutex);
        // Signed: a request on the other core may be a moment newer than now
        if (static_cast<int32_t>(now - _lastRequestMs) > static_cast<int32_t>(WatchedForMs)) {
            _watched = false;
            _latest.reset();
            _drawing.reset();
            return;
        }
        if (_drawing) {
            // Draws over the previous frame next, unless it's still being sent. Nobody can start
            // reading it any more, so the count only goes down
            std::swap(_drawing, _latest);
            _latestMs = now;
            if (_drawing.use_count() > 1) _drawing.reset();
        }
    }
    // use_count() doesn't wait for the last reader's reads by itself
    std::atomic_thread_fence(std::memory_order_acquire);

    // Without memory this frame is skipped, and the next one tries again
    if (!_drawing) {
        _drawing = allocate();
        _outOfMemory = !_drawing;
    }
}

FrameMirror::Answer FrameMirror::request(const uint32_t now) {
    std::lock_guard lock(_mutex);
    _lastRequestMs = now;
    _watched = true;

    // Also when there is a latest frame: without memory for a newer one it would pass for the current picture
    if (_outOfMemory) return {nullptr, NoMemory};
    if (!_latest) return {nullptr, "The panel hasn't drawn a new picture yet"};
    // Signed: the loop task's now may be a moment newer
    if (static_cast<int32_t>(now - _latestMs) > static_cast<int32_t>(StaleAfterMs)) {
        return {nullptr, "The panel hasn't drawn anything new for a moment"};
    }
    if (_sending >= MaxSending) return {nullptr, "Too many people are watching"};
    ++_sending;
    try {
        // Counts the viewer until it's done or gone, whichever way the web server drops the answer
        return {{_latest.get(), [this, frame = _latest](const Frame*) { --_sending; }}, nullptr};
    } catch (const std::bad_alloc&) {
        // No room for the shared_ptr's own bookkeeping. It has already uncounted the viewer
        return {nullptr, NoMemory};
    }
}

std::shared_ptr<FrameMirror::Frame> FrameMirror::allocate() const {
    void* memory = _allocate(sizeof(Frame));
    if (!memory) return nullptr;
    // Starts out black, so nothing else that was in this memory can reach a browser
    try {
        return {new (memory) Frame, [](Frame* frame) { std::free(frame); }};
    } catch (const std::bad_alloc&) {
        return nullptr;  // The shared_ptr has already freed the frame
    }
}
