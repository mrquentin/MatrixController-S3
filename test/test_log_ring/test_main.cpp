#include <unity.h>

#include <cstring>
#include "diag/LogRing.h"

void setUp() {}
void tearDown() {}

namespace {
    LogRing<16> ring;

    void add(const char* text) { ring.append(text, strlen(text)); }
    void expect(const char* text, const std::string& actual) { TEST_ASSERT_EQUAL_STRING(text, actual.c_str()); }
}

void test_reads_what_was_added_since() {
    ring.clear();
    add("one\n");
    uint32_t from = 0;
    expect("one\n", ring.read(from));
    TEST_ASSERT_EQUAL(0, from);
    from = 4;
    expect("", ring.read(from));
    add("two\n");
    expect("two\n", ring.read(from));
    TEST_ASSERT_EQUAL(4, from);
}

void test_keeps_the_newest_from_a_whole_line_on() {
    ring.clear();
    add("first line\n");
    add("second\n");
    add("third\n");
    uint32_t from = 0;
    expect("second\nthird\n", ring.read(from));
    TEST_ASSERT_EQUAL(11, from);
}

void test_position_from_before_a_restart_starts_over() {
    ring.clear();
    add("new\n");
    uint32_t from = 500;
    expect("new\n", ring.read(from));
    TEST_ASSERT_EQUAL(0, from);
}

void test_reads_in_parts() {
    ring.clear();
    add("0123456789\n");
    uint32_t from = 0;
    expect("0123", ring.read(from, 4));
    from = 8;
    expect("89\n", ring.read(from, 4));
}

void test_tail_has_whole_lines() {
    ring.clear();
    add("aaaa\nbbbb\ncc\n");
    expect("cc\n", ring.tail(5));
    expect("aaaa\nbbbb\ncc\n", ring.tail());
    expect("", ring.tail(0));
}

void test_replaces_control_characters() {
    ring.clear();
    add("a\tb\x01\n");
    uint32_t from = 0;
    expect("a b \n", ring.read(from));
}

void test_anything_in_the_memory_is_not_a_log() {
    memset(static_cast<void*>(&ring), 0xA5, sizeof(ring));
    TEST_ASSERT_FALSE(ring.isValid());
    ring.clear();
    TEST_ASSERT_TRUE(ring.isValid());
    expect("", ring.tail());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_reads_what_was_added_since);
    RUN_TEST(test_keeps_the_newest_from_a_whole_line_on);
    RUN_TEST(test_position_from_before_a_restart_starts_over);
    RUN_TEST(test_reads_in_parts);
    RUN_TEST(test_tail_has_whole_lines);
    RUN_TEST(test_replaces_control_characters);
    RUN_TEST(test_anything_in_the_memory_is_not_a_log);
    return UNITY_END();
}
