#include <unity.h>
#include "matrix/RunSchedule.h"

void setUp() {}
void tearDown() {}

void test_waits_for_the_rest_of_the_interval() {
    TEST_ASSERT_EQUAL_UINT32(1000, msUntilRun(5000, 5000, 1000, false));
    TEST_ASSERT_EQUAL_UINT32(1, msUntilRun(5999, 5000, 1000, false));
    TEST_ASSERT_EQUAL_UINT32(0, msUntilRun(6000, 5000, 1000, false));
    TEST_ASSERT_EQUAL_UINT32(0, msUntilRun(9000, 5000, 1000, false));
}

void test_changed_interval_counts_from_the_last_run() {
    constexpr uint32_t Minute = 60000;
    // 20 minutes into a wait of 180: 30 leaves 10 more, 15 is already over
    TEST_ASSERT_EQUAL_UINT32(160 * Minute, msUntilRun(20 * Minute, 0, 180 * Minute, false));
    TEST_ASSERT_EQUAL_UINT32(10 * Minute, msUntilRun(20 * Minute, 0, 30 * Minute, false));
    TEST_ASSERT_EQUAL_UINT32(0, msUntilRun(20 * Minute, 0, 15 * Minute, false));
}

void test_request_is_due_at_once() {
    TEST_ASSERT_EQUAL_UINT32(0, msUntilRun(5000, 5000, 1000, true));
}

void test_millis_starting_over() {
    TEST_ASSERT_EQUAL_UINT32(700, msUntilRun(200, UINT32_MAX - 99, 1000, false));
    TEST_ASSERT_EQUAL_UINT32(0, msUntilRun(900, UINT32_MAX - 99, 1000, false));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_waits_for_the_rest_of_the_interval);
    RUN_TEST(test_changed_interval_counts_from_the_last_run);
    RUN_TEST(test_request_is_due_at_once);
    RUN_TEST(test_millis_starting_over);
    return UNITY_END();
}
