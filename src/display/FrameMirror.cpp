#include "display/FrameMirror.h"

#include <cstdlib>
#include <new>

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

    if (!_latest) return {nullptr, _outOfMemory ? "Not enough memory for the live view" : "The panel hasn't drawn a new picture yet"};
    if (_sending >= MaxSending) return {nullptr, "Too many people are watching"};
    ++_sending;
    // Counts the viewer until it's done or gone, whichever way the web server drops the answer
    return {{_latest.get(), [this, frame = _latest](const Frame*) { --_sending; }}, nullptr};
}

std::shared_ptr<FrameMirror::Frame> FrameMirror::allocate() const {
    void* memory = _allocate(sizeof(Frame));
    if (!memory) return nullptr;
    // Starts out black, so nothing else that was in this memory can reach a browser
    return {new (memory) Frame, [](Frame* frame) { std::free(frame); }};
}
