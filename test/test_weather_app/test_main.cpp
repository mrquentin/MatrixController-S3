#include <unity.h>
#include "../FakeNetwork.h"
// Not in build_src_filter: it only builds with the fakes above
#include "../../apps/weather/WeatherApp.cpp"

namespace {
    constexpr uint32_t Minute = 60 * 1000;

    void configure(WeatherApp& app, const int refreshMinutes) {
        JsonDocument values;
        values["city"] = "Paris";
        values["refreshMinutes"] = refreshMinutes;
        AppSettings settings = AppSettings::write(values.as<JsonObjectConst>());
        app.settings(settings);
    }

    int answer(const std::string& url, JsonDocument& doc) {
        if (url.find("geocoding") != std::string::npos) {
            doc["results"][0]["latitude"] = 48;
        } else {
            doc["current"]["temperature_2m"] = 20;
        }
        return Http::Ok;
    }
    int fail(const std::string&, JsonDocument&) { return -1; }
}

uint32_t Clock::millis() { return 0; }

void setUp() {}
void tearDown() {}

void test_interval_changed_during_a_refresh_is_kept() {
    WeatherApp app;
    PeriodicJob& task = *PeriodicJob::latest;
    configure(app, 180);
    TEST_ASSERT_EQUAL_UINT32(180 * Minute, task.interval);

    answerRequest = [&](const std::string& url, JsonDocument& doc) {
        configure(app, 5);
        return answer(url, doc);
    };
    task.run();
    TEST_ASSERT_EQUAL_UINT32(5 * Minute, task.interval);
}

void test_failed_refresh_is_retried_soon_whatever_the_setting() {
    WeatherApp app;
    PeriodicJob& task = *PeriodicJob::latest;
    configure(app, 15);
    answerRequest = fail;
    task.run();
    TEST_ASSERT_EQUAL_UINT32(RetryIntervalMs, task.interval);
    // Not a reason to wait three hours for the retry
    configure(app, 180);
    TEST_ASSERT_EQUAL_UINT32(RetryIntervalMs, task.interval);

    answerRequest = answer;
    task.run();
    TEST_ASSERT_EQUAL_UINT32(180 * Minute, task.interval);
    TEST_ASSERT_FALSE(task.running);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_interval_changed_during_a_refresh_is_kept);
    RUN_TEST(test_failed_refresh_is_retried_soon_whatever_the_setting);
    return UNITY_END();
}
