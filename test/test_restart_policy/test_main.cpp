#include <initializer_list>
#include <unity.h>
#include "RestartPolicy.h"

using namespace RestartPolicy;

void setUp() {}
void tearDown() {}

// Shortly before millis() starts over
constexpr uint32_t BeforeRollover = UINT32_MAX - 1000;

void test_empty_setup_network_goes_back_to_the_saved_one() {
    TEST_ASSERT_FALSE(leaveSetupMode(true, false, 5000, 5000, 5000));
    TEST_ASSERT_FALSE(leaveSetupMode(true, false, 5000, 5000, 5000 + SetupIdleMs - 1));
    TEST_ASSERT_TRUE(leaveSetupMode(true, false, 5000, 5000, 5000 + SetupIdleMs));
}

void test_setup_mode_stays_for_a_while_after_a_phone_left() {
    // Somebody used the page until a moment before the phone left
    const uint32_t left = 10 * SetupIdleMs;
    TEST_ASSERT_FALSE(leaveSetupMode(true, false, left, left - 1000, left + 1000));
    TEST_ASSERT_FALSE(leaveSetupMode(true, false, left, left - 1000, left + SetupIdleMs - 1));
    TEST_ASSERT_TRUE(leaveSetupMode(true, false, left, left - 1000, left + SetupIdleMs));
}

void test_joined_phone_only_holds_setup_mode_while_somebody_uses_it() {
    // Never used: the phone joined by itself and has been there since
    const uint32_t started = 5000;
    TEST_ASSERT_FALSE(leaveSetupMode(true, true, started + SetupIdleMs, started, started + SetupIdleMs));
    TEST_ASSERT_FALSE(leaveSetupMode(true, true, started + PortalUnusedMs - 1, started, started + PortalUnusedMs - 1));
    TEST_ASSERT_TRUE(leaveSetupMode(true, true, started + PortalUnusedMs, started, started + PortalUnusedMs));

    // Just joined, after nobody was there for long
    TEST_ASSERT_FALSE(leaveSetupMode(true, true, started, started, started + SetupIdleMs));

    // Used long after the setup network started, which counts from then on
    const uint32_t used = started + 5 * PortalUnusedMs;
    TEST_ASSERT_FALSE(leaveSetupMode(true, true, used + 1000, used, used + 1000));
    TEST_ASSERT_FALSE(leaveSetupMode(true, true, used + PortalUnusedMs - 1, used, used + PortalUnusedMs - 1));
    TEST_ASSERT_TRUE(leaveSetupMode(true, true, used + PortalUnusedMs, used, used + PortalUnusedMs));
}

void test_phones_coming_and_going_dont_hold_setup_mode() {
    // Left a moment ago, but nobody used the page
    TEST_ASSERT_FALSE(leaveSetupMode(true, false, PortalUnusedMs - 1000, 0, PortalUnusedMs - 1));
    TEST_ASSERT_TRUE(leaveSetupMode(true, false, PortalUnusedMs - 1000, 0, PortalUnusedMs));
}

void test_setup_mode_stays_without_a_saved_network() {
    for (const bool phoneJoined : {false, true}) {
        TEST_ASSERT_FALSE(leaveSetupMode(false, phoneJoined, 0, 0, SetupIdleMs));
        TEST_ASSERT_FALSE(leaveSetupMode(false, phoneJoined, 0, 0, PortalUnusedMs));
        TEST_ASSERT_FALSE(leaveSetupMode(false, phoneJoined, 0, 0, UINT32_MAX));
    }
}

void test_leaving_setup_mode_across_rollover() {
    constexpr uint32_t Start = BeforeRollover;
    // Only the deadline is past the rollover here, not the time itself
    TEST_ASSERT_FALSE(leaveSetupMode(true, false, Start, Start, Start + 500));
    TEST_ASSERT_FALSE(leaveSetupMode(true, false, Start, Start, Start + SetupIdleMs - 1));
    TEST_ASSERT_TRUE(leaveSetupMode(true, false, Start, Start, Start + SetupIdleMs));

    TEST_ASSERT_FALSE(leaveSetupMode(true, true, Start + 500, Start, Start + 500));
    TEST_ASSERT_FALSE(leaveSetupMode(true, true, Start + PortalUnusedMs - 1, Start, Start + PortalUnusedMs - 1));
    TEST_ASSERT_TRUE(leaveSetupMode(true, true, Start + PortalUnusedMs, Start, Start + PortalUnusedMs));
}

void test_joining_gives_up_on_timeout_or_rejection() {
    TEST_ASSERT_TRUE(keepJoining(3000, 3000, false, false));
    TEST_ASSERT_TRUE(keepJoining(3000, 3000 + JoinTimeoutMs - 1, false, false));
    TEST_ASSERT_FALSE(keepJoining(3000, 3000 + JoinTimeoutMs, false, false));
    TEST_ASSERT_FALSE(keepJoining(3000, 3500, true, false));
}

void test_joining_on_probation_lasts_until_the_firmware_can_be_accepted() {
    for (const bool rejected : {false, true}) {
        TEST_ASSERT_TRUE(keepJoining(3000, 3000 + JoinTimeoutMs, rejected, true));
        TEST_ASSERT_TRUE(keepJoining(3000, 3000 + HealthyAfterMs - 1, rejected, true));
        TEST_ASSERT_FALSE(keepJoining(3000, 3000 + HealthyAfterMs, rejected, true));
    }
}

void test_joining_across_rollover() {
    TEST_ASSERT_TRUE(keepJoining(BeforeRollover, BeforeRollover + 500, false, false));
    TEST_ASSERT_TRUE(keepJoining(BeforeRollover, BeforeRollover + JoinTimeoutMs - 1, false, false));
    TEST_ASSERT_FALSE(keepJoining(BeforeRollover, BeforeRollover + JoinTimeoutMs, false, false));
    TEST_ASSERT_TRUE(keepJoining(BeforeRollover, BeforeRollover + HealthyAfterMs - 1, false, true));
    TEST_ASSERT_FALSE(keepJoining(BeforeRollover, BeforeRollover + HealthyAfterMs, false, true));
}

// Long after the last update, if there was one
constexpr uint32_t LongAgo = 0;

void expectStep(const RestartStep expected, const RestartStep actual) {
    TEST_ASSERT_EQUAL(static_cast<int>(expected), static_cast<int>(actual));
}

void test_restart_waits_for_its_deadline() {
    expectStep(RestartStep::Wait, restartStep(0, false, false, LongAgo, 50000));
    expectStep(RestartStep::Announce, restartStep(50000, false, false, LongAgo, 48000));
    expectStep(RestartStep::Announce, restartStep(50000, false, false, LongAgo, 49999));
    expectStep(RestartStep::Restart, restartStep(50000, false, false, LongAgo, 50000));
    expectStep(RestartStep::Restart, restartStep(50000, false, false, LongAgo, 60000));
}

void test_restart_is_held_on_probation() {
    // Neither announced nor carried out, however long it's overdue
    expectStep(RestartStep::Wait, restartStep(50000, true, false, LongAgo, 49000));
    expectStep(RestartStep::Wait, restartStep(50000, true, false, LongAgo, 50000));
    expectStep(RestartStep::Wait, restartStep(50000, true, false, LongAgo, 80000));
    expectStep(RestartStep::Restart, restartStep(50000, false, false, LongAgo, 80000));
}

void test_restart_is_held_while_an_update_runs() {
    // The update ended probation by starting, with the restart already overdue
    expectStep(RestartStep::Wait, restartStep(50000, false, true, LongAgo, 60000));
    // Started during the announcement
    expectStep(RestartStep::Wait, restartStep(50000, false, true, LongAgo, 49000));
}

void test_overdue_restart_lets_an_ended_update_answer() {
    constexpr uint32_t Ended = 60000;
    expectStep(RestartStep::Announce, restartStep(50000, false, false, Ended, Ended));
    expectStep(RestartStep::Announce, restartStep(50000, false, false, Ended, Ended + UpdateAnswerDelayMs - 1));
    expectStep(RestartStep::Restart, restartStep(50000, false, false, Ended, Ended + UpdateAnswerDelayMs));
    // Its own deadline still counts when that's later
    expectStep(RestartStep::Announce, restartStep(70000, false, false, Ended, Ended + UpdateAnswerDelayMs));
}

void test_restart_across_rollover() {
    // Asked for before millis() starts over, due after it
    constexpr uint32_t Deadline = BeforeRollover + 2000;
    expectStep(RestartStep::Announce, restartStep(Deadline, false, false, BeforeRollover - 60000, BeforeRollover));
    expectStep(RestartStep::Announce, restartStep(Deadline, false, false, BeforeRollover - 60000, Deadline - 1));
    expectStep(RestartStep::Restart, restartStep(Deadline, false, false, BeforeRollover - 60000, Deadline));

    // Overdue, with an update that ended just before
    constexpr uint32_t Overdue = BeforeRollover - 10000;
    expectStep(RestartStep::Announce, restartStep(Overdue, false, false, BeforeRollover, BeforeRollover + 500));
    expectStep(RestartStep::Announce, restartStep(Overdue, false, false, BeforeRollover, BeforeRollover + UpdateAnswerDelayMs - 1));
    expectStep(RestartStep::Restart, restartStep(Overdue, false, false, BeforeRollover, BeforeRollover + UpdateAnswerDelayMs));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_empty_setup_network_goes_back_to_the_saved_one);
    RUN_TEST(test_setup_mode_stays_for_a_while_after_a_phone_left);
    RUN_TEST(test_joined_phone_only_holds_setup_mode_while_somebody_uses_it);
    RUN_TEST(test_phones_coming_and_going_dont_hold_setup_mode);
    RUN_TEST(test_setup_mode_stays_without_a_saved_network);
    RUN_TEST(test_leaving_setup_mode_across_rollover);
    RUN_TEST(test_joining_gives_up_on_timeout_or_rejection);
    RUN_TEST(test_joining_on_probation_lasts_until_the_firmware_can_be_accepted);
    RUN_TEST(test_joining_across_rollover);
    RUN_TEST(test_restart_waits_for_its_deadline);
    RUN_TEST(test_restart_is_held_on_probation);
    RUN_TEST(test_restart_is_held_while_an_update_runs);
    RUN_TEST(test_overdue_restart_lets_an_ended_update_answer);
    RUN_TEST(test_restart_across_rollover);
    return UNITY_END();
}
