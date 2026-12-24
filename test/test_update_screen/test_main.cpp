#include <unity.h>
#include "../FakeDisplay.h"
// Not in build_src_filter: it needs this test's millis() and FirmwareUpdate
#include "../../src/ota/UpdateScreen.cpp"

uint32_t millis() { return 0; }

// Only the state, without the flash writing in FirmwareUpdate.cpp
uint32_t FirmwareUpdate::claim(UpdateSource, size_t, bool) {
    _state = State::Running;
    return ++_attempt;
}
void FirmwareUpdate::complete(uint32_t, const bool succeeded, const char*) {
    _state = succeeded ? State::Installed : State::Failed;
}

void setUp() {}
void tearDown() {}

void test_failure_stays_five_seconds() {
    for (const uint32_t start : {0u, 1u, 1000u, 1001u, UINT32_MAX - 2000, UINT32_MAX - 1, UINT32_MAX}) {
        FakeDisplay display(128, 64);
        FirmwareUpdate update;
        UpdateScreen screen(update);
        TEST_ASSERT_FALSE(screen.draw(display, start));

        update.complete(update.claim(UpdateSource::Upload, 0, false), false);
        TEST_ASSERT_TRUE(screen.draw(display, start));
        TEST_ASSERT_TRUE(display.litPixels() > 0);
        TEST_ASSERT_TRUE(screen.draw(display, start));
        TEST_ASSERT_TRUE(screen.draw(display, start + 1));
        TEST_ASSERT_TRUE(screen.draw(display, start + 4999));
        TEST_ASSERT_FALSE(screen.draw(display, start + 5000));
        // Shown once, not again
        TEST_ASSERT_FALSE(screen.draw(display, start + 5001));
        TEST_ASSERT_FALSE(screen.draw(display, start));
        TEST_ASSERT_EQUAL(1, display.presents);
    }
}

void test_each_failure_is_shown() {
    FakeDisplay display(128, 64);
    FirmwareUpdate update;
    UpdateScreen screen(update);
    for (const uint32_t start : {1000u, 3000u, 20000u}) {
        update.complete(update.claim(UpdateSource::Upload, 0, false), false);
        TEST_ASSERT_TRUE(screen.draw(display, start));
        TEST_ASSERT_TRUE(screen.draw(display, start + 1999));
    }
    TEST_ASSERT_EQUAL(3, display.presents);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_failure_stays_five_seconds);
    RUN_TEST(test_each_failure_is_shown);
    return UNITY_END();
}
