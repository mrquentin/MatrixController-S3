#include "apps/F1Events.h"

#include <algorithm>

namespace F1 {
    namespace {
        constexpr int TopPositions = 10;
        // A new order has to last this long. By then a car that slowed down for the pits or a problem is
        // marked as such, and two cars side by side have sorted it out
        constexpr uint32_t SettleMs = 4000;
        // The gaps are left out now and then, often right after a pass: wait this much longer for them
        constexpr uint32_t WaitForGapMs = 10000;
        // Places lost this long after leaving the pits still come from the stop
        constexpr uint32_t PitEffectMs = 20000;
        // Someone who fell back further than this wasn't overtaken in a fight
        constexpr int32_t MaxOvertakeGapMs = 5000;
        // This many at once is a jump in a replay, or timing that was down
        constexpr size_t MaxPassesAtOnce = 8;

        constexpr int32_t BattleGapMs = 1000;
        // A little more doesn't end a battle that is on
        constexpr int32_t BattleOverGapMs = 1500;
        constexpr int BattleLaps = 2;
        // With half the field in a train, only one of them now and then
        constexpr uint32_t BetweenBattlesMs = 30000;
        // Two who lose touch and find each other again aren't news right away
        constexpr int SameBattleLaps = 8;

        /// Position - 1 of a car, or -1.
        int indexOf(const std::vector<Driver>& drivers, const int car) {
            const auto found = std::find_if(drivers.begin(), drivers.end(), [car](const Driver& d) { return d.number == car; });
            return found == drivers.end() ? -1 : static_cast<int>(found - drivers.begin());
        }

        /// How far the driver at index back is behind the one at front, or -1 if the timing doesn't say.
        int32_t gapBetween(const std::vector<Driver>& drivers, const int front, const int back) {
            if (back == front + 1) return gapMs(drivers[back].interval);
            const int32_t toBack = gapMs(drivers[back].gapToLeader);
            const int32_t toFront = front == 0 ? 0 : gapMs(drivers[front].gapToLeader);
            return toBack < 0 || toFront < 0 ? -1 : toBack - toFront;
        }
    }

    void RaceWatcher::reset() { *this = RaceWatcher{}; }

    bool RaceWatcher::take(RaceEvent& event) {
        if (_events.empty()) return false;
        event = std::move(_events.front());
        _events.erase(_events.begin());
        return true;
    }

    void RaceWatcher::update(const LiveState& state, const uint32_t nowMs) {
        // Going back, or forward by more than a lap: a replay that was moved, or another session
        const bool jumped = state.currentLap < _lap || state.currentLap > _lap + 1;
        _lap = state.currentLap;

        notePitStops(state, nowMs);
        _hasBattle = false;

        // The first lap has too many passes to follow, and there are none behind a safety car. A yellow
        // flag is only for part of the track
        const Flag flag = currentFlag(state);
        const bool racing = isRace(state.kind) && state.sessionStatus == "Started" && state.currentLap > 1 &&
                            (flag == Flag::Green || flag == Flag::Yellow || flag == Flag::DoubleYellow);
        if (jumped) _announced.clear();
        if (!racing || jumped || _order.empty()) {
            _order.clear();
            for (const Driver& driver : state.drivers) _order.push_back(driver.number);
            _passes.clear();
            _duels.clear();
            return;
        }
        findOvertakes(state, nowMs);
        findBattles(state, nowMs);
    }

    void RaceWatcher::notePitStops(const LiveState& state, const uint32_t nowMs) {
        for (const Driver& driver : state.drivers) {
            auto pit = std::find_if(_pits.begin(), _pits.end(), [&](const PitVisit& p) { return p.car == driver.number; });
            if (pit == _pits.end()) pit = _pits.insert(pit, {driver.number, driver.pitStops, 0, false});
            if (driver.inPit || driver.pitOut || driver.pitStops != pit->stops) {
                pit->ever = true;
                pit->lastMs = nowMs;
            }
            pit->stops = driver.pitStops;
        }
    }

    bool RaceWatcher::wasInPit(const int car, const uint32_t nowMs) const {
        const auto pit = std::find_if(_pits.begin(), _pits.end(), [car](const PitVisit& p) { return p.car == car; });
        return pit != _pits.end() && pit->ever && nowMs - pit->lastMs < PitEffectMs;
    }

    void RaceWatcher::findOvertakes(const LiveState& state, const uint32_t nowMs) {
        const std::vector<Driver>& drivers = state.drivers;

        // The settled order without the cars that are gone, and with new ones at the end
        _order.erase(std::remove_if(_order.begin(), _order.end(), [&](const int car) { return indexOf(drivers, car) < 0; }),
                     _order.end());
        for (const Driver& driver : drivers) {
            if (std::find(_order.begin(), _order.end(), driver.number) == _order.end()) _order.push_back(driver.number);
        }

        // Everyone who is ahead of someone they were behind of
        std::vector<Pass> passes;
        for (size_t before = 0; before < _order.size(); ++before) {
            const int passed = _order[before];
            const int passedNow = indexOf(drivers, passed);
            for (size_t later = before + 1; later < _order.size(); ++later) {
                const int by = _order[later];
                if (indexOf(drivers, by) > passedNow) continue;
                const auto known = std::find_if(_passes.begin(), _passes.end(),
                                                [&](const Pass& p) { return p.by == by && p.passed == passed; });
                passes.push_back({by, passed, known == _passes.end() ? nowMs : known->sinceMs});
            }
        }
        _passes = std::move(passes);

        std::vector<Pass> settled;
        for (const Pass& pass : _passes) {
            const uint32_t ageMs = nowMs - pass.sinceMs;
            if (ageMs < SettleMs) continue;
            const bool gapKnown = gapBetween(drivers, indexOf(drivers, pass.by), indexOf(drivers, pass.passed)) >= 0;
            // Cars in the pits have no gap either, but that is decided already
            const bool pits = wasInPit(pass.by, nowMs) || wasInPit(pass.passed, nowMs);
            if (gapKnown || pits || ageMs >= SettleMs + WaitForGapMs) settled.push_back(pass);
        }
        if (settled.empty()) return;

        std::vector<RaceEvent> found;
        for (const Pass& pass : settled) {
            const int by = indexOf(drivers, pass.by);
            const int passed = indexOf(drivers, pass.passed);
            if (by >= TopPositions) continue;
            if (drivers[by].retired || drivers[passed].retired) continue;
            if (wasInPit(pass.by, nowMs) || wasInPit(pass.passed, nowMs)) continue;
            const int32_t gap = gapBetween(drivers, by, passed);
            if (gap < 0 || gap > MaxOvertakeGapMs) continue;

            // Someone who passed several cars is one event, about the one passed last
            const auto same = std::find_if(found.begin(), found.end(),
                                           [&](const RaceEvent& e) { return e.ahead.number == pass.by; });
            if (same == found.end()) {
                found.push_back({RaceEvent::Kind::Overtake, drivers[by], drivers[passed], by + 1, nowMs});
            } else if (passed < indexOf(drivers, same->behind.number)) {
                same->behind = drivers[passed];
            }
        }
        if (found.size() < MaxPassesAtOnce) {
            std::sort(found.begin(), found.end(), [](const RaceEvent& a, const RaceEvent& b) { return a.position < b.position; });
            _events.insert(_events.end(), found.begin(), found.end());
        }

        // Settled passes are part of the order from now on. Sorting by today's position is only right for the
        // pairs that settled, so each is moved by itself
        for (const Pass& pass : settled) {
            const auto by = std::find(_order.begin(), _order.end(), pass.by);
            const auto passed = std::find(_order.begin(), _order.end(), pass.passed);
            if (by > passed) std::rotate(passed, by, by + 1);
        }
    }

    void RaceWatcher::findBattles(const LiveState& state, const uint32_t nowMs) {
        const std::vector<Driver>& drivers = state.drivers;
        std::vector<Duel> duels;
        for (size_t i = 1; i < drivers.size() && i < TopPositions; ++i) {
            const Driver& ahead = drivers[i - 1];
            const Driver& behind = drivers[i];
            if (ahead.inPit || behind.inPit || ahead.pitOut || behind.pitOut || ahead.retired || behind.retired) continue;

            const int first = std::min(ahead.number, behind.number);
            const int second = std::max(ahead.number, behind.number);
            const auto known = std::find_if(_duels.begin(), _duels.end(),
                                            [&](const Duel& d) { return d.first == first && d.second == second; });
            const int32_t gap = gapMs(behind.interval);
            if (gap < 0 || gap >= (known == _duels.end() ? BattleGapMs : BattleOverGapMs)) continue;

            Duel duel = known == _duels.end() ? Duel{first, second, state.currentLap} : *known;
            if (state.currentLap - duel.sinceLap >= BattleLaps) {
                RaceEvent event{RaceEvent::Kind::Battle, ahead, behind, static_cast<int>(i), nowMs};
                if (!_hasBattle) {
                    _battle = event;
                    _hasBattle = true;
                }
                const auto last = std::find_if(_announced.begin(), _announced.end(),
                                               [&](const Duel& d) { return d.first == first && d.second == second; });
                const bool isNew = last == _announced.end() || state.currentLap - last->sinceLap >= SameBattleLaps;
                const bool quiet = _announced.empty() || nowMs - _announcedMs >= BetweenBattlesMs;
                if (isNew && quiet && gap < BattleGapMs) {
                    if (last != _announced.end()) _announced.erase(last);
                    _announced.push_back({first, second, state.currentLap});
                    _announcedMs = nowMs;
                    _events.push_back(std::move(event));
                }
            }
            duels.push_back(duel);
        }
        _duels = std::move(duels);
    }
}
