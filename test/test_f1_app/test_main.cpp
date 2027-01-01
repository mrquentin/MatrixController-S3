#include <unity.h>
#include "../FakeDisplay.h"
#include "../FakeNetwork.h"
// Not in build_src_filter: they only build with the fakes above
#include "../../apps/f1/F1App.cpp"
#include "../../apps/f1/F1Screens.cpp"
#include "../../apps/f1/F1SeasonFeed.cpp"

namespace {
    uint32_t now = 0;
    constexpr int Green = 1;
    constexpr int Red = 5;
    constexpr Color RedBackground{220, 0, 0};
    // Red also closes the pit exit, and the band alternates between the two: a time when it's the
    // flag's turn, 8 s after Returned's answer
    constexpr uint32_t FlagBandTurnMs = 36 * BandAlternateMs;

    /// MultiViewer answering with a race under the given TrackStatus.
    void answerWith(const int trackStatus) {
        answerRequest = [trackStatus](const std::string&, JsonDocument& doc) {
            auto timing = doc["data"]["f1LiveTimingState"].to<JsonObject>();
            timing["SessionInfo"]["Type"] = "Race";
            timing["SessionInfo"]["Name"] = "Race";
            timing["SessionStatus"]["Status"] = "Started";
            timing["TrackStatus"]["Status"] = trackStatus;
            return Http::Ok;
        };
    }
    void answerNothing() {
        answerRequest = [](const std::string&, JsonDocument&) { return -1; };
    }

    void configure(F1App& app, const char* host) {
        JsonDocument values;
        values["host"] = host;
        AppSettings settings = AppSettings::write(values.as<JsonObjectConst>());
        app.settings(settings);
    }

    FakeDisplay render(F1App& app) {
        FakeDisplay display(128, 64);
        app.render(display, now);
        return display;
    }
    bool same(const FakeDisplay& a, const FakeDisplay& b) {
        for (int16_t y = 0; y < a.height(); ++y) {
            for (int16_t x = 0; x < a.width(); ++x) if (!(a.at(x, y) == b.at(x, y))) return false;
        }
        return true;
    }
    bool redFullScreen(const FakeDisplay& display) { return display.at(0, 0) == RedBackground; }
    bool redBand(const FakeDisplay& display) {
        return !redFullScreen(display) && display.at(0, 63) == RedBackground;
    }

    /// What an app that just started shows while it waits for its first answer.
    FakeDisplay connectingScreen() {
        F1App app;
        configure(app, "pc");
        app.activate();
        return render(app);
    }
    FakeDisplay unreachableScreen() {
        F1App app;
        configure(app, "pc");
        app.activate();
        answerNothing();
        PeriodicJob::latest->run();
        return render(app);
    }

    /// An app that showed a green flag race and was then left for awayMs.
    struct Returned {
        F1App app;
        PeriodicJob* task = PeriodicJob::latest;

        explicit Returned(const uint32_t awayMs) {
            now = 100000;
            configure(app, "pc");
            app.activate();
            answerWith(Green);
            task->run();
            render(app);
            app.deactivate();
            now += awayMs;
        }
    };
}

uint32_t Clock::millis() { return now; }
int64_t Clock::epochMs() { return 0; }
tm Clock::localTime(int64_t) { return {}; }

void setUp() {}
void tearDown() {}

void test_flag_change_goes_full_screen_then_to_the_band() {
    Returned f1(0);
    f1.app.activate();
    f1.task->run();
    TEST_ASSERT_FALSE(redFullScreen(render(f1.app)));
    answerWith(Red);
    f1.task->run();
    TEST_ASSERT_TRUE(redFullScreen(render(f1.app)));
    now = FlagBandTurnMs;
    TEST_ASSERT_TRUE(redBand(render(f1.app)));
}

void test_flag_that_changed_while_away_is_not_new() {
    Returned f1(5000);
    f1.app.activate();
    // Recent enough to show meanwhile
    TEST_ASSERT_FALSE(same(connectingScreen(), render(f1.app)));
    answerWith(Red);
    f1.task->run();
    now = FlagBandTurnMs;
    TEST_ASSERT_TRUE(redBand(render(f1.app)));
}

void test_old_data_is_not_shown_on_return() {
    const uint32_t away[] = {
        StaleAfterMs + 1, 3600000,
        // Past half of millis()'s range, where the difference turns negative
        30UL * 24 * 3600 * 1000,
    };
    for (const uint32_t awayMs : away) {
        Returned f1(awayMs);
        f1.app.activate();
        const FakeDisplay display = render(f1.app);
        TEST_ASSERT_TRUE(same(connectingScreen(), display));
    }
}

void test_first_question_on_return_asks_for_the_same_session() {
    Returned f1(60000);
    answerRequest = [](const std::string&, JsonDocument& doc) {
        doc["data"]["f1LiveTimingState"]["SessionInfo"]["Type"] = "Qualifying";
        doc["data"]["f1LiveTimingState"]["SessionInfo"]["Name"] = "Qualifying";
        return Http::Ok;
    };
    f1.app.activate();
    f1.task->run();
    f1.task->run();
    const std::string during = lastPayload;
    f1.app.deactivate();
    now += 60000;
    f1.app.activate();
    f1.task->run();
    TEST_ASSERT_EQUAL_STRING(during.c_str(), lastPayload.c_str());
    // Which is more than an app that knows nothing yet asks for
    F1App fresh;
    configure(fresh, "pc");
    PeriodicJob::latest->run();
    TEST_ASSERT_LESS_THAN(during.size(), lastPayload.size());
}

void test_answer_from_an_earlier_activation_is_dropped() {
    Returned f1(60000);
    answerRequest = [&](const std::string&, JsonDocument& doc) {
        // The app is left and returned to while this request is underway
        f1.app.deactivate();
        f1.app.activate();
        answerWith(Red);
        return answerRequest(std::string(), doc);
    };
    f1.app.activate();
    f1.task->run();
    const FakeDisplay display = render(f1.app);
    TEST_ASSERT_TRUE(same(connectingScreen(), display));
}

void test_data_goes_stale_without_a_poll_finishing() {
    Returned f1(0);
    f1.app.activate();
    now += StaleAfterMs;
    const FakeDisplay last = render(f1.app);
    now += 1;
    const FakeDisplay stale = render(f1.app);
    TEST_ASSERT_FALSE(same(unreachableScreen(), last));
    TEST_ASSERT_TRUE(same(unreachableScreen(), stale));
}

void test_answer_newer_than_the_frame_is_not_stale() {
    Returned f1(0);
    f1.app.activate();
    now += 3;
    f1.task->run();
    now -= 3;
    const FakeDisplay display = render(f1.app);
    TEST_ASSERT_FALSE(same(unreachableScreen(), display));
}

void test_failed_polls_keep_recent_data() {
    Returned f1(0);
    f1.app.activate();
    const FakeDisplay before = render(f1.app);
    answerNothing();
    f1.task->run();
    TEST_ASSERT_TRUE(same(before, render(f1.app)));
    TEST_ASSERT_EQUAL_UINT32(RetryIntervalMs, f1.task->interval);
}

void test_host_is_taken_out_of_what_was_pasted() {
    for (const char* text : {"192.168.1.20", "  192.168.1.20", "\t192.168.1.20 ", " http://192.168.1.20:10101/ "}) {
        F1App app;
        configure(app, text);
        JsonDocument values;
        AppSettings settings = AppSettings::read(values.to<JsonObject>());
        app.settings(settings);
        TEST_ASSERT_EQUAL_STRING("192.168.1.20", values["host"].as<const char*>());
    }
    F1App app;
    configure(app, "   ");
    JsonDocument values;
    AppSettings settings = AppSettings::read(values.to<JsonObject>());
    app.settings(settings);
    TEST_ASSERT_EQUAL_STRING("", values["host"].as<const char*>());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_flag_change_goes_full_screen_then_to_the_band);
    RUN_TEST(test_flag_that_changed_while_away_is_not_new);
    RUN_TEST(test_old_data_is_not_shown_on_return);
    RUN_TEST(test_first_question_on_return_asks_for_the_same_session);
    RUN_TEST(test_answer_from_an_earlier_activation_is_dropped);
    RUN_TEST(test_data_goes_stale_without_a_poll_finishing);
    RUN_TEST(test_answer_newer_than_the_frame_is_not_stale);
    RUN_TEST(test_failed_polls_keep_recent_data);
    RUN_TEST(test_host_is_taken_out_of_what_was_pasted);
    return UNITY_END();
}
