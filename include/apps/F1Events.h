#pragma once

#ifndef _F1EVENTS_h
#define _F1EVENTS_h

#include <cstdint>
#include <string>
#include <vector>
#include "apps/F1Timing.h"

namespace F1 {
    /// Something that happened in a race and is worth looking up for.
    struct RaceEvent {
        enum class Kind : uint8_t { Overtake, Battle };
        Kind kind = Kind::Overtake;
        Driver ahead;         // who overtook, or who defends
        Driver behind;
        int position = 0;     // of the driver ahead
        uint32_t atMs = 0;
    };

    /// Finds overtakes and battles for the top 10 by comparing one answer with those before.
    /// Pure logic: give it every new LiveState, then take the events.
    class RaceWatcher {
    public:
        void reset();
        void update(const LiveState& state, uint32_t nowMs);

        /// Takes the oldest event out into event. Returns false if there is none.
        bool take(RaceEvent& event);

        /// The battle furthest up the order right now, or nullptr. It's valid until the next update().
        [[nodiscard]] const RaceEvent* battle() const { return _hasBattle ? &_battle : nullptr; }

    private:
        struct Pass {
            int by, passed;       // car numbers
            uint32_t sinceMs;
        };
        struct Duel {
            int first, second;    // car numbers, the lower one first: it goes on when they swap places
            int sinceLap;
        };
        struct PitVisit {
            int car;
            int stops;
            uint32_t lastMs;
            bool ever;
        };

        void findOvertakes(const LiveState& state, uint32_t nowMs);
        void findBattles(const LiveState& state, uint32_t nowMs);
        void notePitStops(const LiveState& state, uint32_t nowMs);
        [[nodiscard]] bool wasInPit(int car, uint32_t nowMs) const;

        std::vector<int> _order;       // car numbers, with only the passes that were settled
        std::vector<Pass> _passes;     // not settled yet
        std::vector<Duel> _duels;
        std::vector<Duel> _announced;  // battles there was an event for, and in which lap
        uint32_t _announcedMs = 0;     // when the last of them was
        std::vector<PitVisit> _pits;
        std::vector<RaceEvent> _events;
        RaceEvent _battle;
        bool _hasBattle = false;
        int _lap = 0;
    };
}

#endif
