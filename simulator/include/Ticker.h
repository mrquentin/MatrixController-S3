#pragma once
#include <cstdint>

/// Arduino's timer. PeriodicTask only starts it when there is no memory for a task, which never
/// happens here.
class Ticker {
public:
    template <typename T>
    void attach_ms(uint32_t, void (*)(T), T) {}
    void detach() {}
    [[nodiscard]] bool active() const { return false; }
};
