#include <unity.h>
#include <string>
#include <ArduinoJson.h>
#include "SystemSettings.h"

void setUp() {}
void tearDown() {}

namespace {
    SystemSettings customized() {
        SystemSettings settings;
        settings.debug = false;
        settings.timezone = "JST-9";
        settings.display.brightness = 40;
        settings.display.doubleBuffer = false;
        settings.display.orientation = OrientationMode::UpsideDown;
        return settings;
    }

    void apply(SystemSettings& settings, const char* json) {
        JsonDocument doc;
        TEST_ASSERT_FALSE(deserializeJson(doc, json));
        readSettings(settings, doc.as<JsonObjectConst>());
    }

    std::string toJson(const SystemSettings& settings) {
        JsonDocument doc;
        writeSettings(settings, doc.to<JsonObject>());
        std::string json;
        serializeJson(doc, json);
        return json;
    }

    void assertSame(const SystemSettings& expected, const SystemSettings& actual) {
        TEST_ASSERT_EQUAL_STRING(toJson(expected).c_str(), toJson(actual).c_str());
    }
}

void test_an_empty_file_gives_the_defaults() {
    SystemSettings settings;
    readSettings(settings, JsonObjectConst());
    assertSame(SystemSettings(), settings);
    TEST_ASSERT_TRUE(settings.debug);
    TEST_ASSERT_EQUAL_STRING("UTC0", settings.timezone.c_str());
    TEST_ASSERT_EQUAL(MaxBrightness, settings.display.brightness);
}

void test_missing_settings_keep_their_value() {
    SystemSettings settings = customized();
    apply(settings, "{}");
    assertSame(customized(), settings);

    apply(settings, R"({"debug":true})");
    SystemSettings expected = customized();
    expected.debug = true;
    assertSame(expected, settings);

    apply(settings, R"({"display":{"brightness":90}})");
    expected.display.brightness = 90;
    assertSame(expected, settings);
}

void test_wrong_types_keep_their_value() {
    for (const char* bad : {R"({"debug":"yes","timezone":5,"display":7})", R"({"display":[1,2]})",
                            R"({"debug":null,"timezone":null,"display":null})",
                            R"({"display":{"brightness":"90","doubleBuffer":1,"orientation":"sideways"}})",
                            R"({"display":{"brightness":-1}})", R"({"display":{"brightness":300}})",
                            "[]", "[1]", "5", "\"text\"", "null"}) {
        SystemSettings settings = customized();
        apply(settings, bad);
        assertSame(customized(), settings);
    }
}

void test_brightness_is_limited() {
    SystemSettings settings = customized();
    apply(settings, R"({"display":{"brightness":200}})");
    TEST_ASSERT_EQUAL(MaxBrightness, settings.display.brightness);
}

void test_read_after_write_round_trips() {
    SystemSettings restored;
    apply(restored, toJson(customized()).c_str());
    assertSame(customized(), restored);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_an_empty_file_gives_the_defaults);
    RUN_TEST(test_missing_settings_keep_their_value);
    RUN_TEST(test_wrong_types_keep_their_value);
    RUN_TEST(test_brightness_is_limited);
    RUN_TEST(test_read_after_write_round_trips);
    return UNITY_END();
}
