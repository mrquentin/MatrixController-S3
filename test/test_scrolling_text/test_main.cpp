#include <unity.h>
#include "../FakeDisplay.h"
#include "display/ScrollingText.h"
#include "display/Text.h"

namespace {
    constexpr uint16_t Width = 64;
    constexpr uint16_t Height = 8;
    constexpr const char* Message = "Hello";

    bool same(const FakeDisplay& a, const FakeDisplay& b) {
        for (int16_t y = 0; y < Height; ++y) {
            for (int16_t x = 0; x < Width; ++x) if (!(a.at(x, y) == b.at(x, y))) return false;
        }
        return true;
    }

    /// The frame totalMs after startMs, with one drawn every stepMs on the way.
    FakeDisplay scrolled(const uint32_t startMs, const uint32_t stepMs, const uint32_t totalMs,
                         const char* message = Message) {
        ScrollingText text;
        text.setText(message);
        text.setSpeed(40);
        FakeDisplay display(Width, Height);
        for (uint32_t t = 0; t <= totalMs; t += stepMs) {
            display.clear();
            text.draw(display, startMs + t);
        }
        return display;
    }

    FakeDisplay textAt(const int32_t x) {
        FakeDisplay display(Width, Height);
        drawText(display, x, 0, Message, Colors::White);
        return display;
    }

    int32_t cycleLength() { return Width + textWidth(Message); }
}

void setUp() {}
void tearDown() {}

void test_position_does_not_depend_on_the_frame_rate() {
    // 1.6 s: still in the first round, on the pixel. 24 s: several rounds on
    for (const uint32_t total : {1600u, 24000u}) {
        const auto distance = static_cast<int32_t>(total * 40 / 1000);
        const FakeDisplay expected = textAt(Width - distance % cycleLength());
        TEST_ASSERT_TRUE(expected.litPixels() > 0);
        for (const uint32_t step : {16u, 100u, 160u, 800u, total}) {
            TEST_ASSERT_TRUE(same(expected, scrolled(0, step, total)));
        }
    }
}

void test_millis_starting_over() {
    const FakeDisplay expected = scrolled(0, 100, 24000);
    TEST_ASSERT_TRUE(same(expected, scrolled(UINT32_MAX - 1234, 100, 24000)));
    TEST_ASSERT_TRUE(same(expected, scrolled(UINT32_MAX - 1234, 24000, 24000)));
}

void test_empty_text_draws_nothing() {
    TEST_ASSERT_EQUAL(0, scrolled(0, 100, 24000, "").litPixels());
    TEST_ASSERT_EQUAL(0, scrolled(0, 24000, 24000, "").outOfBounds);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_position_does_not_depend_on_the_frame_rate);
    RUN_TEST(test_millis_starting_over);
    RUN_TEST(test_empty_text_draws_nothing);
    return UNITY_END();
}
