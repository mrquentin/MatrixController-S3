#include <unity.h>

#include "diag/ResetHistory.h"

void setUp() {}
void tearDown() {}

namespace {
    void add(JsonDocument& history, const char* json) {
        JsonDocument entry;
        TEST_ASSERT_FALSE(deserializeJson(entry, json));
        ResetHistory::add(history, entry.as<JsonObjectConst>());
    }
}

void test_newest_come_first_and_old_ones_go() {
    JsonDocument history;
    history.to<JsonArray>();
    for (size_t i = 0; i < ResetHistory::MaxEntries + 3; ++i) {
        JsonDocument entry;
        entry["ranSeconds"] = i;
        ResetHistory::add(history, entry.as<JsonObjectConst>());
    }
    TEST_ASSERT_EQUAL(ResetHistory::MaxEntries, history.size());
    TEST_ASSERT_EQUAL(ResetHistory::MaxEntries + 2, history[0]["ranSeconds"].as<size_t>());
    TEST_ASSERT_EQUAL(3, history[ResetHistory::MaxEntries - 1]["ranSeconds"].as<size_t>());
}

void test_only_the_newest_logs_stay() {
    JsonDocument history;
    for (int i = 0; i < 4; ++i) {
        add(history, R"({"reason":"PANIC","log":"text"})");
        add(history, R"({"reason":"SOFTWARE"})");
    }
    TEST_ASSERT_EQUAL(8, history.size());
    TEST_ASSERT_FALSE(history[1]["log"].isNull());
    TEST_ASSERT_FALSE(history[5]["log"].isNull());
    TEST_ASSERT_TRUE(history[7]["log"].isNull());
    TEST_ASSERT_EQUAL_STRING("PANIC", history[7]["reason"]);
}

void test_describes_a_crash() {
    JsonDocument history;
    add(history, R"({"reason":"PANIC","fault":true,"version":"v1.2.0","app":"weather","ranSeconds":5400,"time":1767350000,
        "heapFree":90000,"crash":{"what":"LoadProhibited","task":"apps-http","otherTask":"loopTask","core":0,
        "backtrace":["0x42001234","0x42005678"]},"log":"one\ntwo"})");
    TEST_ASSERT_EQUAL_STRING(
        "* PANIC (fault)\n"
        "  last seen: 2026-01-02 10:33:20 UTC\n"
        "  had run for: 5400 s\n"
        "  firmware: v1.2.0\n"
        "  app on the panel: weather\n"
        "  free heap: 90000 bytes\n"
        "  crash: LoadProhibited\n"
        "  task: apps-http\n"
        "  task on the other core: loopTask\n"
        "  core: 0 \n"
        "  backtrace: 0x42001234 0x42005678\n"
        "  log before it:\n"
        "    one\n"
        "    two\n",
        ResetHistory::describe(history.as<JsonArrayConst>()).c_str());
}

void test_describes_a_power_cut() {
    JsonDocument history;
    add(history, R"({"reason":"POWER_ON","fault":false})");
    TEST_ASSERT_EQUAL_STRING("* POWER_ON\n", ResetHistory::describe(history.as<JsonArrayConst>()).c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_newest_come_first_and_old_ones_go);
    RUN_TEST(test_only_the_newest_logs_stay);
    RUN_TEST(test_describes_a_crash);
    RUN_TEST(test_describes_a_power_cut);
    return UNITY_END();
}
