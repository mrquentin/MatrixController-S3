#include <unity.h>
#include <algorithm>
#include <functional>
#include <map>
#include <vector>
// Not in build_src_filter: it only builds with the stand-ins for FreeRTOS in test/
#include "../../src/apps/PeriodicTask.cpp"

// The task runs on the test's own thread. While it waits, the clock moves on to whatever happens next
namespace {
    constexpr uint32_t Second = 1000;
    constexpr uint32_t Minute = 60 * Second;
    struct TestOver {};

    uint32_t now;
    uint32_t endMs;
    bool notified;
    bool memoryLeft;
    TaskFunction_t taskEntry;
    void* taskParameter;
    /// What happens while the task waits, by time
    std::multimap<uint32_t, std::function<void()>> events;
    /// When the job ran
    std::vector<uint32_t> runs;

    void runTask(const uint32_t untilMs) {
        endMs = untilMs;
        TEST_ASSERT_NOT_NULL(taskEntry);
        try {
            taskEntry(taskParameter);
        } catch (const TestOver&) {}
    }

    void assertRuns(const std::vector<uint32_t>& expected) {
        TEST_ASSERT_EQUAL(expected.size(), runs.size());
        TEST_ASSERT_EQUAL_UINT32_ARRAY(expected.data(), runs.data(), expected.size());
    }

    void job() {
        runs.push_back(now);
        // A task that never waits would go on for ever
        if (runs.size() > 100) throw TestOver();
    }
}

uint32_t millis() { return now; }
void Log::printf(const char*, ...) {}

BaseType_t xTaskCreatePinnedToCore(const TaskFunction_t entry, const char*, uint32_t, void* parameter, UBaseType_t,
                                   TaskHandle_t* handle, BaseType_t) {
    if (!memoryLeft) return 0;
    taskEntry = entry;
    taskParameter = parameter;
    *handle = parameter;
    return pdPASS;
}
void xTaskNotifyGive(TaskHandle_t) { notified = true; }
uint32_t ulTaskNotifyTake(BaseType_t, const TickType_t wait) {
    const uint64_t wakeMs = wait == portMAX_DELAY ? UINT64_MAX : uint64_t{now} + wait;
    while (!notified) {
        const uint64_t eventMs = events.empty() ? UINT64_MAX : events.begin()->first;
        const uint64_t nextMs = std::min(wakeMs, eventMs);
        if (nextMs > endMs) throw TestOver();
        now = static_cast<uint32_t>(nextMs);
        if (wakeMs <= eventMs) return 0;
        const auto event = events.begin()->second;
        events.erase(events.begin());
        event();
    }
    notified = false;
    return 1;
}

void setUp() {
    now = 0;
    notified = false;
    memoryLeft = true;
    taskEntry = nullptr;
    events.clear();
    runs.clear();
    Ticker::latest = nullptr;
}
void tearDown() {}

void test_runs_at_once_then_at_the_interval() {
    PeriodicTask task("test", 4096, job);
    task.setInterval(Minute);
    TEST_ASSERT_NULL(taskEntry);
    task.setEnabled(true);
    runTask(3 * Minute);
    assertRuns({0, Minute, 2 * Minute, 3 * Minute});
}

void test_waits_longer_than_71_minutes() {
    PeriodicTask task("test", 4096, job);
    task.setInterval(180 * Minute);
    task.setEnabled(true);
    runTask(360 * Minute);
    assertRuns({0, 180 * Minute, 360 * Minute});
}

void test_changed_interval_applies_to_the_wait_underway() {
    PeriodicTask task("test", 4096, job);
    task.setInterval(60 * Minute);
    task.setEnabled(true);
    // Clicking through the settings asks for nothing until one of them is over
    for (uint32_t i = 0; i < 5; ++i) {
        events.emplace(10 * Minute + i * Second, [&task, i] { task.setInterval((30 + i) * Minute); });
    }
    events.emplace(40 * Minute, [&] { task.setInterval(5 * Minute); });
    runTask(45 * Minute);
    assertRuns({0, 34 * Minute, 40 * Minute, 45 * Minute});
}

void test_request_during_a_run_leads_to_one_more() {
    PeriodicTask* self = nullptr;
    PeriodicTask task("test", 4096, [&] {
        job();
        if (runs.size() == 1) {
            self->runNow();
            self->runNow();
        }
    });
    self = &task;
    task.setInterval(Minute);
    task.setEnabled(true);
    runTask(Minute);
    assertRuns({0, 0, Minute});
}

void test_pauses_while_disabled() {
    PeriodicTask task("test", 4096, job);
    task.setInterval(Minute);
    task.setEnabled(true);
    events.emplace(90 * Second, [&] { task.setEnabled(false); });
    events.emplace(10 * Minute, [&] { task.setInterval(Second); });
    events.emplace(20 * Minute, [&] { task.setEnabled(true); });
    runTask(20 * Minute);
    assertRuns({0, Minute, 20 * Minute});
}

void test_is_created_later_without_enough_memory() {
    memoryLeft = false;
    PeriodicTask task("test", 4096, job);
    task.setEnabled(true);
    TEST_ASSERT_NULL(taskEntry);
    TEST_ASSERT_EQUAL_UINT32(10 * Second, Ticker::interval);

    const auto retry = Ticker::latest;
    retry();
    TEST_ASSERT_NULL(taskEntry);
    TEST_ASSERT_TRUE(static_cast<bool>(Ticker::latest));

    memoryLeft = true;
    retry();
    TEST_ASSERT_FALSE(static_cast<bool>(Ticker::latest));
    runTask(0);
    assertRuns({0});
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_runs_at_once_then_at_the_interval);
    RUN_TEST(test_waits_longer_than_71_minutes);
    RUN_TEST(test_changed_interval_applies_to_the_wait_underway);
    RUN_TEST(test_request_during_a_run_leads_to_one_more);
    RUN_TEST(test_pauses_while_disabled);
    RUN_TEST(test_is_created_later_without_enough_memory);
    return UNITY_END();
}
