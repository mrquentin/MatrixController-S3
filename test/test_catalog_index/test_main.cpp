#include <unity.h>
#include "apps/CatalogIndex.h"

namespace {
    JsonDocument index() {
        JsonDocument doc;
        deserializeJson(doc, R"({"apps": [
            {"id": "demo", "name": "Demo", "description": "Shows things", "versions": [
                {"version": "1.9.0", "api": "1.0", "path": "demo/1.9.0.tar", "size": 100, "sha256": "0123456789012345678901234567890123456789012345678901234567890123",
                 "permissions": {"hosts": ["a.example"], "lan": ""}},
                {"version": "1.10.0", "api": "1.0", "path": "demo/1.10.0.tar", "size": 200, "sha256": "0123456789012345678901234567890123456789012345678901234567890123"},
                {"version": "2.0.0", "api": "2.0", "path": "demo/2.0.0.tar", "size": 300, "sha256": "0123456789012345678901234567890123456789012345678901234567890123"},
                {"version": "0.9.0", "api": "1.0", "path": "../../other/catalog/demo.tar", "size": 100, "sha256": "0123456789012345678901234567890123456789012345678901234567890123"}
            ]},
            {"id": "../evil", "name": "No", "versions": []},
            {"id": "future", "versions": [{"version": "1.0.0", "api": "3.0"}]}
        ]})");
        return doc;
    }
}

void setUp() {}
void tearDown() {}

void test_offers_the_newest_version_that_runs_here() {
    const JsonDocument doc = index();
    JsonDocument out;
    CatalogIndex::describe(doc.as<JsonObjectConst>(), out.to<JsonArray>());
    TEST_ASSERT_EQUAL(2, out.size());
    // 1.10 comes after 1.9, and 2.0 needs other firmware
    TEST_ASSERT_EQUAL_STRING("1.10.0", out[0]["version"]);
    TEST_ASSERT_EQUAL(200, out[0]["size"].as<int>());
    TEST_ASSERT_TRUE(out[1]["version"].isNull());
    TEST_ASSERT_EQUAL_STRING("future", out[1]["name"]);
}

void test_finds_a_version() {
    const JsonDocument doc = index();
    CatalogIndex::Download download;
    TEST_ASSERT_TRUE(CatalogIndex::find(doc.as<JsonObjectConst>(), "demo", "1.9.0", download));
    TEST_ASSERT_EQUAL_STRING("demo/1.9.0.tar", download.path.c_str());
    TEST_ASSERT_EQUAL_STRING("a.example", download.permissions.hosts[0].c_str());
    TEST_ASSERT_FALSE(CatalogIndex::find(doc.as<JsonObjectConst>(), "demo", "1.8.0", download));
    TEST_ASSERT_FALSE(CatalogIndex::find(doc.as<JsonObjectConst>(), "nope", "1.9.0", download));
    // Points out of the repository
    TEST_ASSERT_FALSE(CatalogIndex::find(doc.as<JsonObjectConst>(), "demo", "0.9.0", download));
}

void test_paths_stay_in_the_repository() {
    TEST_ASSERT_TRUE(CatalogIndex::isSafePath("demo/1.0.0.tar"));
    for (const char* path : {"", "/demo.tar", "../demo.tar", "demo/../../x", "https://evil.com/x", "demo.tar?x", "demo tar", "demo%2f"}) {
        TEST_ASSERT_FALSE(CatalogIndex::isSafePath(path));
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_offers_the_newest_version_that_runs_here);
    RUN_TEST(test_finds_a_version);
    RUN_TEST(test_paths_stay_in_the_repository);
    return UNITY_END();
}
