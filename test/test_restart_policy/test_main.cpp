#include <initializer_list>
#include <unity.h>
#include "RestartPolicy.h"

using namespace RestartPolicy;

void setUp() {}
void tearDown() {}

// Shortly before millis() starts over
constexpr uint32_t BeforeRollover = UINT32_MAX - 1000;

void test_idle_setup_mode_goes_back_to_the_saved_network() {
    TEST_ASSERT_FALSE(leaveSetupMode(true, false, 5000, 5000));
    TEST_ASSERT_FALSE(leaveSetupMode(true, false, 5000, 5000 + SetupIdleMs - 1));
    TEST_ASSERT_TRUE(leaveSetupMode(true, false, 5000, 5000 + SetupIdleMs));
}

void test_setup_mode_stays_while_a_phone_is_joined() {
    TEST_ASSERT_FALSE(leaveSetupMode(true, true, 0, SetupIdleMs));
    TEST_ASSERT_FALSE(leaveSetupMode(true, true, 0, 10 * SetupIdleMs));
}

void test_setup_mode_stays_for_a_while_after_a_phone_left() {
    // Running for long, but a phone was there until a moment ago
    const uint32_t left = 10 * SetupIdleMs;
    TEST_ASSERT_FALSE(leaveSetupMode(true, false, left, left + 1000));
    TEST_ASSERT_TRUE(leaveSetupMode(true, false, left, left + SetupIdleMs));
}

void test_setup_mode_stays_without_a_saved_network() {
    TEST_ASSERT_FALSE(leaveSetupMode(false, false, 0, SetupIdleMs));
    TEST_ASSERT_FALSE(leaveSetupMode(false, false, 0, UINT32_MAX));
}

void test_idle_time_across_rollover() {
    // Only the deadline is past the rollover here, not the time itself
    TEST_ASSERT_FALSE(leaveSetupMode(true, false, BeforeRollover, BeforeRollover + 500));
    TEST_ASSERT_FALSE(leaveSetupMode(true, false, BeforeRollover, BeforeRollover + SetupIdleMs - 1));
    TEST_ASSERT_TRUE(leaveSetupMode(true, false, BeforeRollover, BeforeRollover + SetupIdleMs));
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

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_idle_setup_mode_goes_back_to_the_saved_network);
    RUN_TEST(test_setup_mode_stays_while_a_phone_is_joined);
    RUN_TEST(test_setup_mode_stays_for_a_while_after_a_phone_left);
    RUN_TEST(test_setup_mode_stays_without_a_saved_network);
    RUN_TEST(test_idle_time_across_rollover);
    RUN_TEST(test_joining_gives_up_on_timeout_or_rejection);
    RUN_TEST(test_joining_on_probation_lasts_until_the_firmware_can_be_accepted);
    RUN_TEST(test_joining_across_rollover);
    return UNITY_END();
}
