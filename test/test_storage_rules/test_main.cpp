#include <unity.h>
#include <cstdio>
#include <string>
#include <ArduinoJson.h>
#include "StorageRules.h"

using namespace StorageRules;
using Nvs::Lookup;
using Storage::Status;

void setUp() {}
void tearDown() {}

namespace {
    constexpr Lookup Lookups[] = {Lookup::Present, Lookup::Absent, Lookup::Unknown};
    constexpr Status Statuses[] = {Status::Ok, Status::BadFile, Status::Incomplete, Status::Damaged, Status::Unavailable};

    void assertBoot(const BootAction expected, const bool mounted, const bool readable, const bool superblock, const Lookup used) {
        char message[96];
        snprintf(message, sizeof(message), "mounted %d, readable %d, superblock %d, used %d", mounted, readable,
                 superblock, static_cast<int>(used));
        TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(expected), static_cast<int>(atBoot(mounted, readable, superblock, used)), message);
    }

    void assertStatus(const Status expected, const Status actual) {
        TEST_ASSERT_EQUAL(static_cast<int>(expected), static_cast<int>(actual));
    }

    void assertContent(const Content expected, const Content actual) {
        TEST_ASSERT_EQUAL(static_cast<int>(expected), static_cast<int>(actual));
    }

    struct NoMemory : ArduinoJson::Allocator {
        void* allocate(size_t) override { return nullptr; }
        void deallocate(void*) override {}
        void* reallocate(void*, size_t) override { return nullptr; }
    };
}

void test_boot_uses_whatever_mounts() {
    for (const bool readable : {false, true}) {
        for (const bool superblock : {false, true}) {
            for (const Lookup used : Lookups) assertBoot(BootAction::Use, true, readable, superblock, used);
        }
    }
}

void test_boot_leaves_unreadable_flash_alone() {
    for (const bool superblock : {false, true}) {
        for (const Lookup used : Lookups) assertBoot(BootAction::ReportUnavailable, false, false, superblock, used);
    }
}

void test_boot_never_formats_over_a_superblock() {
    for (const Lookup used : Lookups) assertBoot(BootAction::ReportDamaged, false, true, true, used);
}

void test_boot_formats_only_a_board_known_to_be_new() {
    assertBoot(BootAction::Format, false, true, false, Lookup::Absent);
    // A files upload cut off early erased the superblocks
    assertBoot(BootAction::ReportDamaged, false, true, false, Lookup::Present);
    assertBoot(BootAction::ReportDamaged, false, true, false, Lookup::Unknown);
}

void test_failed_upload_that_wrote_something() {
    for (const Status before : Statuses) assertStatus(Status::Damaged, afterFailedUpload(false, true, before));

    assertStatus(Status::Incomplete, afterFailedUpload(true, true, Status::Ok));
    assertStatus(Status::Incomplete, afterFailedUpload(true, true, Status::BadFile));
    assertStatus(Status::Incomplete, afterFailedUpload(true, true, Status::Incomplete));
    // Saving stays off, as there may still be a file to protect
    assertStatus(Status::Damaged, afterFailedUpload(true, true, Status::Damaged));
    assertStatus(Status::Unavailable, afterFailedUpload(true, true, Status::Unavailable));
}

void test_failed_upload_that_wrote_nothing() {
    for (const Status before : Statuses) assertStatus(before, afterFailedUpload(true, false, before));

    assertStatus(Status::Damaged, afterFailedUpload(false, false, Status::Damaged));
    assertStatus(Status::Unavailable, afterFailedUpload(false, false, Status::Unavailable));
    // Not usable without being mounted, whatever it was before
    assertStatus(Status::Unavailable, afterFailedUpload(false, false, Status::Ok));
    assertStatus(Status::Unavailable, afterFailedUpload(false, false, Status::BadFile));
    assertStatus(Status::Unavailable, afterFailedUpload(false, false, Status::Incomplete));
}

void test_parses_a_settings_file() {
    JsonDocument doc;
    assertContent(Content::Valid, parse(R"({"debug":false})", doc));
    TEST_ASSERT_TRUE(doc["debug"].is<bool>());
    assertContent(Content::Valid, parse("{}", doc));
}

void test_a_bad_file_leaves_nothing_behind() {
    for (const char* bad : {"", "{\"debug\":true,", "{\"debug\":true,\"x\":\"cut o", "\xFF\xFF\xFF\xFF", "garbage", "[]", "5", "null"}) {
        JsonDocument doc;
        assertContent(Content::Bad, parse(bad, doc));
        TEST_ASSERT_TRUE_MESSAGE(doc.isNull(), bad);
    }
}

void test_running_out_of_memory_is_not_a_bad_file() {
    NoMemory allocator;
    JsonDocument doc(&allocator);
    assertContent(Content::OutOfMemory, parse(R"({"timezone":"CET-1CEST,M3.5.0,M10.5.0/3"})", doc));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_boot_uses_whatever_mounts);
    RUN_TEST(test_boot_leaves_unreadable_flash_alone);
    RUN_TEST(test_boot_never_formats_over_a_superblock);
    RUN_TEST(test_boot_formats_only_a_board_known_to_be_new);
    RUN_TEST(test_failed_upload_that_wrote_something);
    RUN_TEST(test_failed_upload_that_wrote_nothing);
    RUN_TEST(test_parses_a_settings_file);
    RUN_TEST(test_a_bad_file_leaves_nothing_behind);
    RUN_TEST(test_running_out_of_memory_is_not_a_bad_file);
    return UNITY_END();
}
