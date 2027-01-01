#include <unity.h>
#include "../../apps/f1/F1Events.h"

namespace {
    using F1::RaceEvent;

    /// A race with cars 1 to 12 in order, two seconds apart, that the watcher has already seen once.
    struct Race {
        F1::RaceWatcher watcher;
        F1::LiveState state;
        uint32_t now = 1000;

        Race() {
            state.kind = F1::SessionKind::Race;
            state.sessionStatus = "Started";
            state.trackStatus = 1;
            state.currentLap = 5;
            for (int car = 1; car <= 12; ++car) {
                F1::Driver driver;
                driver.number = car;
                driver.interval = "+2.000";
                state.drivers.push_back(driver);
            }
            measure();
            step(0);
        }
        /// Fills in the gaps to the leader.
        void measure() {
            int32_t toLeader = 0;
            for (F1::Driver& driver : state.drivers) {
                if (&driver != &state.drivers.front()) toLeader += F1::gapMs(driver.interval);
                driver.gapToLeader = "+" + std::to_string(toLeader / 1000) + ".000";
            }
        }
        void step(const uint32_t ms) {
            now += ms;
            watcher.update(state, now);
        }
        void run(const uint32_t ms) { for (uint32_t t = 0; t < ms; t += 1000) step(1000); }
        void swap(const int position) { std::swap(state.drivers[position - 1], state.drivers[position]); }
        F1::Driver& car(const int number) {
            for (F1::Driver& driver : state.drivers) if (driver.number == number) return driver;
            TEST_FAIL_MESSAGE("no such car");
            return state.drivers[0];
        }
        void expectNothing() {
            RaceEvent event;
            TEST_ASSERT_FALSE(watcher.take(event));
        }
        void expectPass(const int by, const int passed, const int position) {
            RaceEvent event;
            TEST_ASSERT_TRUE(watcher.take(event));
            TEST_ASSERT_TRUE(event.kind == RaceEvent::Kind::Overtake);
            TEST_ASSERT_EQUAL(by, event.ahead.number);
            TEST_ASSERT_EQUAL(passed, event.behind.number);
            TEST_ASSERT_EQUAL(position, event.position);
        }
    };
}

void setUp() {}
void tearDown() {}

void test_overtake_counts_once_it_lasts() {
    Race race;
    race.swap(3);
    race.run(3000);
    race.expectNothing();
    race.run(3000);
    race.expectPass(4, 3, 3);
    race.run(20000);
    race.expectNothing();
}

void test_passing_two_cars_is_one_overtake() {
    Race race;
    race.swap(4);
    race.swap(3);
    race.run(6000);
    race.expectPass(5, 3, 3);
    race.expectNothing();
}

void test_a_pass_that_is_undone_is_none() {
    Race race;
    race.swap(3);
    race.run(3000);
    race.swap(3);
    race.run(10000);
    race.expectNothing();
}

void test_pit_stops_are_not_overtakes() {
    Race race;
    race.car(3).inPit = true;
    race.swap(3);
    race.run(10000);
    race.car(3).inPit = false;
    race.car(3).pitStops = 1;
    // The next one goes by as car 3 comes out
    race.swap(4);
    race.run(30000);
    race.expectNothing();
    // A fight later on counts again
    race.swap(4);
    race.run(6000);
    race.expectPass(3, 5, 4);
}

void test_retirements_and_cars_far_behind_are_not_overtaken() {
    Race race;
    race.car(3).retired = true;
    race.swap(3);
    race.run(10000);
    race.expectNothing();

    Race other;
    other.swap(3);
    other.car(3).interval = "+9.000";
    other.run(10000);
    other.expectNothing();
}

void test_waits_for_a_gap_that_is_missing() {
    Race race;
    race.swap(3);
    race.car(3).interval = "";
    race.run(6000);
    race.expectNothing();
    race.car(3).interval = "+0.400";
    race.run(1000);
    race.expectPass(4, 3, 3);
}

void test_only_the_top_ten() {
    Race race;
    race.swap(11);
    race.run(6000);
    race.expectNothing();
    race.swap(10);
    race.run(6000);
    race.expectPass(12, 10, 10);
}

void test_nothing_behind_the_safety_car_or_on_the_first_lap() {
    for (const bool firstLap : {false, true}) {
        Race race;
        if (firstLap) race.state.currentLap = 1;
        else race.state.trackStatus = 4;
        race.run(1000);
        race.swap(3);
        race.run(10000);
        race.state.currentLap = firstLap ? 2 : 5;
        race.state.trackStatus = 1;
        race.run(10000);
        race.expectNothing();
    }
}

void test_moving_a_replay_is_not_racing() {
    Race race;
    race.state.currentLap = 30;
    race.swap(3);
    race.swap(7);
    race.run(10000);
    race.expectNothing();
}

void test_battle_after_two_laps_within_a_second() {
    Race race;
    race.car(3).interval = "+0.800";
    race.run(5000);
    race.state.currentLap = 6;
    race.run(5000);
    TEST_ASSERT_NULL(race.watcher.battle());
    race.expectNothing();
    race.state.currentLap = 7;
    race.run(5000);

    RaceEvent event;
    TEST_ASSERT_TRUE(race.watcher.take(event));
    TEST_ASSERT_TRUE(event.kind == RaceEvent::Kind::Battle);
    TEST_ASSERT_EQUAL(2, event.ahead.number);
    TEST_ASSERT_EQUAL(3, event.behind.number);
    TEST_ASSERT_EQUAL(2, event.position);
    TEST_ASSERT_NOT_NULL(race.watcher.battle());

    // It goes on without being announced again, also while the gap is a little longer
    race.car(3).interval = "+1.300";
    race.run(60000);
    TEST_ASSERT_NOT_NULL(race.watcher.battle());
    race.car(3).interval = "+1.600";
    race.run(1000);
    TEST_ASSERT_NULL(race.watcher.battle());
    race.expectNothing();
}

void test_battles_are_announced_one_at_a_time() {
    Race race;
    race.car(3).interval = "+0.800";
    race.car(7).interval = "+0.500";
    race.run(1000);
    for (race.state.currentLap = 6; race.state.currentLap < 7; ++race.state.currentLap) race.run(1000);
    race.run(5000);
    RaceEvent event;
    TEST_ASSERT_TRUE(race.watcher.take(event));
    TEST_ASSERT_EQUAL(3, event.behind.number);
    race.expectNothing();
    race.run(30000);
    TEST_ASSERT_TRUE(race.watcher.take(event));
    TEST_ASSERT_EQUAL(7, event.behind.number);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_overtake_counts_once_it_lasts);
    RUN_TEST(test_passing_two_cars_is_one_overtake);
    RUN_TEST(test_a_pass_that_is_undone_is_none);
    RUN_TEST(test_pit_stops_are_not_overtakes);
    RUN_TEST(test_retirements_and_cars_far_behind_are_not_overtaken);
    RUN_TEST(test_waits_for_a_gap_that_is_missing);
    RUN_TEST(test_only_the_top_ten);
    RUN_TEST(test_nothing_behind_the_safety_car_or_on_the_first_lap);
    RUN_TEST(test_moving_a_replay_is_not_racing);
    RUN_TEST(test_battle_after_two_laps_within_a_second);
    RUN_TEST(test_battles_are_announced_one_at_a_time);
    return UNITY_END();
}
