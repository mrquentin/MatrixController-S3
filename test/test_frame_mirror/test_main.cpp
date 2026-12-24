#include <unity.h>
#include <atomic>
#include <cstdlib>
#include <new>
#include <thread>
#include <vector>
#include "display/FrameMirror.h"

namespace {
    int allocations = 0;
    bool memoryLeft = true;
    std::atomic<bool> newFails{false};

    void* allocate(const size_t bytes) {
        if (!memoryLeft) return nullptr;
        ++allocations;
        void* memory = std::malloc(bytes);
        // Whatever was there before must not show up in a frame
        std::fill_n(static_cast<uint8_t*>(memory), bytes, 0xAA);
        return memory;
    }

    void drawFrame(FrameMirror& mirror, const Color color, const uint32_t now) {
        mirror.fill(color);
        mirror.present(now);
    }

    bool allPixels(const FrameMirror::Frame& frame, const Color color) {
        for (const Color& pixel : frame.pixels) {
            if (!(pixel == color)) return false;
        }
        return true;
    }

    /// Asks for a first frame and draws until there is one
    void startWatching(FrameMirror& mirror, const Color color, const uint32_t now) {
        TEST_ASSERT_NULL(mirror.request(now).frame.get());
        mirror.present(now);
        drawFrame(mirror, color, now);
    }
}

// What shared_ptr allocates its reference count with
void* operator new(const size_t bytes) {
    void* memory = newFails ? nullptr : std::malloc(bytes);
    if (!memory) throw std::bad_alloc();
    return memory;
}
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, size_t) noexcept { std::free(memory); }

void setUp() {
    allocations = 0;
    memoryLeft = true;
}
void tearDown() {}

void test_unwatched_panel_uses_no_memory() {
    FrameMirror mirror(allocate);
    for (uint32_t now = 0; now < 1000; now += 16) drawFrame(mirror, Colors::Red, now);
    TEST_ASSERT_EQUAL(0, allocations);
}

void test_first_request_starts_the_mirror() {
    FrameMirror mirror(allocate);
    const auto first = mirror.request(100);
    TEST_ASSERT_NULL(first.frame.get());
    TEST_ASSERT_EQUAL_STRING("The panel hasn't drawn a new picture yet", first.problem);

    // Half drawn when the request came, so this frame isn't copied
    drawFrame(mirror, Colors::Red, 110);
    TEST_ASSERT_NULL(mirror.request(111).frame.get());
    drawFrame(mirror, Colors::Green, 126);
    const auto second = mirror.request(130);
    TEST_ASSERT_NULL(second.problem);
    TEST_ASSERT_TRUE(allPixels(*second.frame, Colors::Green));
}

void test_drawing_calls_and_bytes_sent() {
    FrameMirror mirror(allocate);
    mirror.request(0);
    mirror.present(0);
    // A new buffer is black, whatever was in its memory
    mirror.setPixel(PanelWidth - 1, PanelHeight - 1, {1, 2, 3});
    mirror.fillRect(1, 0, 3, 2, {4, 5, 6});
    mirror.present(16);

    const auto frame = mirror.request(17).frame;
    const auto* bytes = reinterpret_cast<const uint8_t*>(frame.get());
    TEST_ASSERT_EQUAL(4 + 128 * 64 * 3, sizeof(FrameMirror::Frame));
    const uint8_t start[] = {128, 0, 64, 0, 0, 0, 0, 4, 5, 6, 4, 5, 6, 0, 0, 0};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(start, bytes, sizeof(start));
    const uint8_t secondRow[] = {0, 0, 0, 4, 5, 6, 4, 5, 6, 0, 0, 0};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(secondRow, bytes + 4 + 128 * 3, sizeof(secondRow));
    const uint8_t end[] = {0, 0, 0, 1, 2, 3};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(end, bytes + sizeof(FrameMirror::Frame) - sizeof(end), sizeof(end));
}

void test_a_frame_being_sent_never_changes() {
    FrameMirror mirror(allocate);
    startWatching(mirror, Colors::Red, 0);
    const auto held = mirror.request(1).frame;
    for (uint32_t now = 16; now < 200; now += 16) drawFrame(mirror, Colors::Blue, now);
    TEST_ASSERT_TRUE(allPixels(*held, Colors::Red));
    TEST_ASSERT_TRUE(allPixels(*mirror.request(200).frame, Colors::Blue));
    // The one held, the latest and the one being drawn, reused from then on
    TEST_ASSERT_EQUAL(3, allocations);
}

void test_two_buffers_are_enough_between_requests() {
    FrameMirror mirror(allocate);
    startWatching(mirror, Colors::Red, 0);
    for (uint32_t now = 16; now < 2000; now += 16) {
        drawFrame(mirror, Colors::Blue, now);
        mirror.request(now);
    }
    TEST_ASSERT_EQUAL(2, allocations);
}

void test_viewers_are_limited_and_leaving_makes_room() {
    FrameMirror mirror(allocate);
    startWatching(mirror, Colors::Red, 0);
    std::vector<std::shared_ptr<const FrameMirror::Frame>> viewers;
    for (int i = 0; i < FrameMirror::MaxSending; ++i) {
        drawFrame(mirror, Colors::Red, 16);
        viewers.push_back(mirror.request(16).frame);
        TEST_ASSERT_NOT_NULL(viewers.back().get());
    }
    const auto refused = mirror.request(17);
    TEST_ASSERT_NULL(refused.frame.get());
    TEST_ASSERT_EQUAL_STRING("Too many people are watching", refused.problem);

    // However long they take, every viewer has a frame of its own, plus the latest and the one being drawn
    for (uint32_t now = 32; now < 1000; now += 16) drawFrame(mirror, Colors::Red, now);
    TEST_ASSERT_EQUAL(FrameMirror::MaxSending + 2, allocations);

    viewers.pop_back();
    TEST_ASSERT_NOT_NULL(mirror.request(1001).frame.get());
}

void test_memory_is_given_back_when_nobody_watches() {
    FrameMirror mirror(allocate);
    startWatching(mirror, Colors::Red, 0);
    std::shared_ptr<const FrameMirror::Frame> held = mirror.request(100).frame;

    drawFrame(mirror, Colors::Green, 100 + FrameMirror::WatchedForMs);
    TEST_ASSERT_NOT_NULL(mirror.request(100).frame.get());
    drawFrame(mirror, Colors::Green, 101 + FrameMirror::WatchedForMs);

    // Coming back starts over rather than showing the old frame
    const int before = allocations;
    TEST_ASSERT_NULL(mirror.request(200 + FrameMirror::WatchedForMs).frame.get());
    TEST_ASSERT_EQUAL(before, allocations);
    // Only the slow viewer's reference is left
    TEST_ASSERT_EQUAL(1, held.use_count());
    TEST_ASSERT_TRUE(allPixels(*held, Colors::Red));
}

void test_watching_across_the_millis_rollover() {
    FrameMirror mirror(allocate);
    startWatching(mirror, Colors::Red, UINT32_MAX - 10);
    drawFrame(mirror, Colors::Green, 20);
    TEST_ASSERT_TRUE(allPixels(*mirror.request(21).frame, Colors::Green));
    // A request stamped just after the frame's own time, by the other core
    drawFrame(mirror, Colors::Blue, 20);
    TEST_ASSERT_TRUE(allPixels(*mirror.request(22).frame, Colors::Blue));
}

void test_a_stuck_panel_does_not_pass_for_live() {
    FrameMirror mirror(allocate);
    startWatching(mirror, Colors::Red, 0);
    uint32_t now = 0;
    // Watched all along, but nothing is drawn any more
    for (; now <= FrameMirror::StaleAfterMs; now += 100) TEST_ASSERT_NOT_NULL(mirror.request(now).frame.get());
    for (; now < 10000; now += 100) {
        TEST_ASSERT_EQUAL_STRING("The panel hasn't drawn anything new for a moment", mirror.request(now).problem);
    }
    drawFrame(mirror, Colors::Green, now);
    TEST_ASSERT_TRUE(allPixels(*mirror.request(now).frame, Colors::Green));
}

void test_running_out_of_memory() {
    FrameMirror mirror(allocate);
    memoryLeft = false;
    mirror.request(0);
    drawFrame(mirror, Colors::Red, 0);
    drawFrame(mirror, Colors::Red, 16);
    TEST_ASSERT_EQUAL_STRING("Not enough memory for the live view", mirror.request(17).problem);

    // Works again as soon as there is some
    memoryLeft = true;
    mirror.present(32);
    drawFrame(mirror, Colors::Green, 48);
    const auto latest = mirror.request(49).frame;
    TEST_ASSERT_TRUE(allPixels(*latest, Colors::Green));

    // Running out later: the last frame would pass for the current one
    auto held = mirror.request(50).frame;
    memoryLeft = false;
    drawFrame(mirror, Colors::Blue, 64);
    drawFrame(mirror, Colors::Red, 80);
    TEST_ASSERT_EQUAL_STRING("Not enough memory for the live view", mirror.request(81).problem);
    TEST_ASSERT_TRUE(allPixels(*held, Colors::Green));
    held.reset();

    memoryLeft = true;
    mirror.present(96);
    drawFrame(mirror, Colors::White, 112);
    TEST_ASSERT_TRUE(allPixels(*mirror.request(113).frame, Colors::White));
}

void test_running_out_of_memory_for_bookkeeping() {
    FrameMirror mirror(allocate);
    mirror.request(0);
    newFails = true;
    mirror.present(0);
    newFails = false;
    TEST_ASSERT_EQUAL_STRING("Not enough memory for the live view", mirror.request(1).problem);

    mirror.present(16);
    drawFrame(mirror, Colors::Green, 32);
    newFails = true;
    for (int i = 0; i <= FrameMirror::MaxSending; ++i) {
        TEST_ASSERT_EQUAL_STRING("Not enough memory for the live view", mirror.request(33).problem);
    }
    newFails = false;
    // None of those count as viewers
    TEST_ASSERT_TRUE(allPixels(*mirror.request(34).frame, Colors::Green));
}

void test_frames_do_not_tear_between_tasks() {
    FrameMirror mirror(allocate);
    std::atomic<bool> done{false};
    std::atomic<int> checked{0};
    std::atomic<int> torn{0};
    std::vector<std::thread> viewers;
    for (int i = 0; i < FrameMirror::MaxSending; ++i) {
        viewers.emplace_back([&] {
            while (!done) {
                const auto frame = mirror.request(0).frame;
                if (!frame) continue;
                const Color color = frame->pixels[0];
                if (!allPixels(*frame, color)) ++torn;
                ++checked;
            }
        });
    }
    // The frame number as a colour, so any mix of two frames shows
    for (uint32_t i = 1; i < 3000 || checked < 100; ++i) drawFrame(mirror, Color::fromHex(i), 0);
    done = true;
    for (std::thread& viewer : viewers) viewer.join();
    TEST_ASSERT_EQUAL(0, torn);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_unwatched_panel_uses_no_memory);
    RUN_TEST(test_first_request_starts_the_mirror);
    RUN_TEST(test_drawing_calls_and_bytes_sent);
    RUN_TEST(test_a_frame_being_sent_never_changes);
    RUN_TEST(test_two_buffers_are_enough_between_requests);
    RUN_TEST(test_viewers_are_limited_and_leaving_makes_room);
    RUN_TEST(test_memory_is_given_back_when_nobody_watches);
    RUN_TEST(test_watching_across_the_millis_rollover);
    RUN_TEST(test_a_stuck_panel_does_not_pass_for_live);
    RUN_TEST(test_running_out_of_memory);
    RUN_TEST(test_running_out_of_memory_for_bookkeeping);
    RUN_TEST(test_frames_do_not_tear_between_tasks);
    return UNITY_END();
}
