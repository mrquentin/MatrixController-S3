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

    void assertFields(const SystemSettings& settings, const bool debug, const char* timezone, const int brightness,
                      const bool doubleBuffer, const OrientationMode orientation) {
        TEST_ASSERT_EQUAL(debug, settings.debug);
        TEST_ASSERT_EQUAL_STRING(timezone, settings.timezone.c_str());
        TEST_ASSERT_EQUAL(brightness, settings.display.brightness);
        TEST_ASSERT_EQUAL(doubleBuffer, settings.display.doubleBuffer);
        TEST_ASSERT_EQUAL(static_cast<int>(orientation), static_cast<int>(settings.display.orientation));
    }
}

void test_a_missing_file_gives_the_defaults() {
    SystemSettings settings;
    readSettings(settings, JsonObjectConst());
    assertFields(settings, true, "UTC0", 128, true, OrientationMode::Auto);
}

void test_reads_every_setting() {
    SystemSettings settings;
    apply(settings, R"({"debug":false,"timezone":"JST-9","display":{"brightness":40,"doubleBuffer":false,"orientation":"upsideDown"}})");
    assertFields(settings, false, "JST-9", 40, false, OrientationMode::UpsideDown);
}

void test_writes_every_setting() {
    TEST_ASSERT_EQUAL_STRING(
        R"({"debug":false,"timezone":"JST-9","display":{"brightness":40,"doubleBuffer":false,"orientation":"upsideDown"}})",
        toJson(customized()).c_str());
}

void test_missing_settings_keep_their_value() {
    SystemSettings settings = customized();
    apply(settings, "{}");
    assertFields(settings, false, "JST-9", 40, false, OrientationMode::UpsideDown);
    apply(settings, R"({"debug":true})");
    assertFields(settings, true, "JST-9", 40, false, OrientationMode::UpsideDown);
    apply(settings, R"({"timezone":"EST5EDT"})");
    assertFields(settings, true, "EST5EDT", 40, false, OrientationMode::UpsideDown);
    apply(settings, R"({"display":{"brightness":90}})");
    assertFields(settings, true, "EST5EDT", 90, false, OrientationMode::UpsideDown);
    apply(settings, R"({"display":{"doubleBuffer":true}})");
    assertFields(settings, true, "EST5EDT", 90, true, OrientationMode::UpsideDown);
    apply(settings, R"({"display":{"orientation":"upright"}})");
    assertFields(settings, true, "EST5EDT", 90, true, OrientationMode::Upright);
}

void test_wrong_types_keep_their_value() {
    for (const char* bad : {R"({"debug":"yes","timezone":5,"display":7})", R"({"display":[1,2]})",
                            R"({"debug":null,"timezone":null,"display":null})",
                            R"({"display":{"brightness":"90","doubleBuffer":1,"orientation":"sideways"}})",
                            R"({"display":{"brightness":-1}})", R"({"display":{"brightness":300}})",
                            "[]", "[1]", "5", "\"text\"", "null"}) {
        SystemSettings settings = customized();
        apply(settings, bad);
        assertFields(settings, false, "JST-9", 40, false, OrientationMode::UpsideDown);
    }
}

void test_brightness_is_limited() {
    for (const char* json : {R"({"display":{"brightness":129}})", R"({"display":{"brightness":255}})"}) {
        SystemSettings settings = customized();
        apply(settings, json);
        TEST_ASSERT_EQUAL(128, settings.display.brightness);
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_missing_file_gives_the_defaults);
    RUN_TEST(test_reads_every_setting);
    RUN_TEST(test_writes_every_setting);
    RUN_TEST(test_missing_settings_keep_their_value);
    RUN_TEST(test_wrong_types_keep_their_value);
    RUN_TEST(test_brightness_is_limited);
    return UNITY_END();
}
