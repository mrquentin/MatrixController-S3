#pragma once

#include <cstdint>
#include <functional>

/// Arduino's timer. The test calls the callback itself.
class Ticker {
public:
    template <typename T>
    void attach_ms(const uint32_t intervalMs, void (*callback)(T), T argument) {
        interval = intervalMs;
        latest = [callback, argument] { callback(argument); };
        _active = true;
    }
    void detach() { _active = false; latest = nullptr; }
    bool active() const { return _active; }

    static inline uint32_t interval = 0;
    static inline std::function<void()> latest;

private:
    bool _active = false;
};
