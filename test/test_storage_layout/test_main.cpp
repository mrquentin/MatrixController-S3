#include <unity.h>
#include <cstring>
#include "LittleFsLayout.h"

using namespace LittleFsLayout;

void setUp() {}
void tearDown() {}

namespace {
    // The start of blocks 0 and 1 of an image made by "pio run -t buildfs"
    constexpr uint8_t First[HeadLength] = {0x01, 0x00, 0x00, 0x00, 0xF0, 0x0F, 0xFF, 0xF7,
                                           0x6C, 0x69, 0x74, 0x74, 0x6C, 0x65, 0x66, 0x73};
    constexpr uint8_t Second[HeadLength] = {0x02, 0x00, 0x00, 0x00, 0xF0, 0x0F, 0xFF, 0xF7,
                                            0x6C, 0x69, 0x74, 0x74, 0x6C, 0x65, 0x66, 0x73};

    struct Filled {
        uint8_t bytes[HeadLength];
        explicit Filled(const uint8_t value) { memset(bytes, value, sizeof(bytes)); }
    };
    const Filled Erased(0xFF);
    const Filled Zeroed(0x00);
}

void test_finds_a_file_system() {
    TEST_ASSERT_TRUE(hasSuperblock(First, Second));
}

void test_one_copy_is_enough() {
    TEST_ASSERT_TRUE(hasSuperblock(First, Erased.bytes));
    TEST_ASSERT_TRUE(hasSuperblock(Erased.bytes, Second));
    TEST_ASSERT_TRUE(hasSuperblock(Zeroed.bytes, Second));
}

void test_ignores_a_damaged_revision_and_tag() {
    uint8_t damaged[HeadLength];
    memcpy(damaged, First, sizeof(damaged));
    memset(damaged, 0x00, MagicOffset);
    TEST_ASSERT_TRUE(hasSuperblock(damaged, Erased.bytes));
}

void test_erased_flash_has_none() {
    TEST_ASSERT_FALSE(hasSuperblock(Erased.bytes, Erased.bytes));
    TEST_ASSERT_FALSE(hasSuperblock(Zeroed.bytes, Zeroed.bytes));
}

void test_a_fat_image_has_none() {
    // Boot sector: jump, OEM name, 512 bytes per sector
    constexpr uint8_t Fat[HeadLength] = {0xEB, 0xFE, 0x90, 'M', 'S', 'D', 'O', 'S', '5', '.', '0', 0x00, 0x02, 0x01, 0x01, 0x00};
    TEST_ASSERT_FALSE(hasSuperblock(Fat, Erased.bytes));
}

void test_the_text_elsewhere_does_not_count() {
    uint8_t text[HeadLength] = {};
    memcpy(text, "littlefs", 8);
    TEST_ASSERT_FALSE(hasSuperblock(text, text));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_finds_a_file_system);
    RUN_TEST(test_one_copy_is_enough);
    RUN_TEST(test_ignores_a_damaged_revision_and_tag);
    RUN_TEST(test_erased_flash_has_none);
    RUN_TEST(test_a_fat_image_has_none);
    RUN_TEST(test_the_text_elsewhere_does_not_count);
    return UNITY_END();
}
