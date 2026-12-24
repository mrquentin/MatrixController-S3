#include <unity.h>
#include "display/FrameStats.h"

void setUp() {}
void tearDown() {}

namespace {
    /// Draws a frame every stepMs, and returns the time of the last one
    uint32_t drawFor(FrameStats& stats, uint32_t now, const uint32_t durationMs, const uint32_t stepMs) {
        for (uint32_t elapsed = 0; elapsed < durationMs; elapsed += stepMs) stats.frame(now += stepMs);
        return now;
    }
}

void test_nothing_to_report_before_a_full_window() {
    FrameStats stats;
    TEST_ASSERT_EQUAL_FLOAT(0, stats.read(1000).framesPerSecond);
    stats.frame(1000);
    const uint32_t now = drawFor(stats, 1000, FrameStats::WindowMs - 100, 20);
    TEST_ASSERT_EQUAL_FLOAT(0, stats.read(now).framesPerSecond);
}

void test_rate_and_slowest_frame() {
    FrameStats stats;
    stats.frame(1000);
    uint32_t now = drawFor(stats, 1000, 2000, 20);
    stats.frame(now += 120);
    now = drawFor(stats, now, 2880, 20);
    const auto figures = stats.read(now);
    // 100 + 1 + 144 frames in 5 seconds
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 49.0f, figures.framesPerSecond);
    TEST_ASSERT_EQUAL(120, figures.slowestMs);

    // The hiccup is forgotten once a whole window went by without one
    now = drawFor(stats, now, FrameStats::WindowMs, 20);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f, stats.read(now).framesPerSecond);
    TEST_ASSERT_EQUAL(20, stats.read(now).slowestMs);
}

void test_millis_rollover() {
    FrameStats stats;
    const uint32_t start = UINT32_MAX - 2500;
    stats.frame(start);
    const uint32_t now = drawFor(stats, start, FrameStats::WindowMs, 20);
    TEST_ASSERT_LESS_THAN(start, now);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f, stats.read(now).framesPerSecond);
    TEST_ASSERT_EQUAL(20, stats.read(now).slowestMs);
}

void test_another_screen_is_not_a_slow_frame() {
    FrameStats stats;
    stats.frame(0);
    uint32_t now = drawFor(stats, 0, FrameStats::WindowMs, 20);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f, stats.read(now).framesPerSecond);
    // During an update no frames are counted, so the old rate would be wrong
    stats.pause();
    TEST_ASSERT_EQUAL_FLOAT(0, stats.read(now + 1).framesPerSecond);
    now += 2000;
    stats.frame(now);
    TEST_ASSERT_EQUAL_FLOAT(0, stats.read(now).framesPerSecond);
    now = drawFor(stats, now, FrameStats::WindowMs, 25);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 40.0f, stats.read(now).framesPerSecond);
    TEST_ASSERT_EQUAL(25, stats.read(now).slowestMs);
}

void test_a_long_stall_is_a_slow_frame() {
    FrameStats stats;
    stats.frame(0);
    uint32_t now = drawFor(stats, 0, FrameStats::WindowMs, 20);
    // Nothing recent to report while it lasts
    TEST_ASSERT_EQUAL_FLOAT(0, stats.read(now + FrameStats::WindowMs + 1).framesPerSecond);
    stats.frame(now += 8000);
    TEST_ASSERT_EQUAL(8000, stats.read(now).slowestMs);
}

void test_reading_while_the_loop_draws_a_newer_frame() {
    FrameStats stats;
    stats.frame(0);
    const uint32_t now = drawFor(stats, 0, FrameStats::WindowMs, 20);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f, stats.read(now - 1).framesPerSecond);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_nothing_to_report_before_a_full_window);
    RUN_TEST(test_rate_and_slowest_frame);
    RUN_TEST(test_millis_rollover);
    RUN_TEST(test_another_screen_is_not_a_slow_frame);
    RUN_TEST(test_a_long_stall_is_a_slow_frame);
    RUN_TEST(test_reading_while_the_loop_draws_a_newer_frame);
    return UNITY_END();
}
