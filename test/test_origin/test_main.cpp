#include <unity.h>
#include "web/Origin.h"

void setUp() {}
void tearDown() {}

void test_same_origin() {
    TEST_ASSERT_TRUE(isSameOrigin("http://matrixcontroller.local", "matrixcontroller.local"));
    TEST_ASSERT_TRUE(isSameOrigin("http://192.168.1.5", "192.168.1.5"));
    TEST_ASSERT_TRUE(isSameOrigin("http://localhost:5173", "localhost:5173"));
    // Behind an HTTPS proxy that keeps the Host header
    TEST_ASSERT_TRUE(isSameOrigin("https://matrix.example.com", "matrix.example.com"));
}

void test_different_host() {
    TEST_ASSERT_FALSE(isSameOrigin("http://example.com", "matrixcontroller.local"));
    TEST_ASSERT_FALSE(isSameOrigin("https://example.com", "192.168.1.5"));
    TEST_ASSERT_FALSE(isSameOrigin("http://192.168.1.6", "192.168.1.5"));
}

void test_a_host_that_only_starts_or_ends_the_same() {
    TEST_ASSERT_FALSE(isSameOrigin("http://matrixcontroller.local.example.com", "matrixcontroller.local"));
    TEST_ASSERT_FALSE(isSameOrigin("http://evil-matrixcontroller.local", "matrixcontroller.local"));
    TEST_ASSERT_FALSE(isSameOrigin("http://www.matrixcontroller.local", "matrixcontroller.local"));
    TEST_ASSERT_FALSE(isSameOrigin("http://matrixcontroller", "matrixcontroller.local"));
    TEST_ASSERT_FALSE(isSameOrigin("http://192.168.1.50", "192.168.1.5"));
    TEST_ASSERT_FALSE(isSameOrigin("http://192.168.1.5", "192.168.1.50"));
}

void test_different_port() {
    TEST_ASSERT_FALSE(isSameOrigin("http://192.168.1.5:8080", "192.168.1.5"));
    TEST_ASSERT_FALSE(isSameOrigin("http://192.168.1.5", "192.168.1.5:8080"));
    TEST_ASSERT_FALSE(isSameOrigin("http://192.168.1.5:8080", "192.168.1.5:8081"));
}

void test_default_ports() {
    TEST_ASSERT_TRUE(isSameOrigin("http://192.168.1.5:80", "192.168.1.5"));
    TEST_ASSERT_TRUE(isSameOrigin("http://192.168.1.5", "192.168.1.5:80"));
    TEST_ASSERT_TRUE(isSameOrigin("https://matrix.example.com", "matrix.example.com:443"));
    TEST_ASSERT_TRUE(isSameOrigin("https://matrix.example.com:443", "matrix.example.com"));
    // The other scheme's default is a port like any other
    TEST_ASSERT_FALSE(isSameOrigin("http://matrix.example.com", "matrix.example.com:443"));
    TEST_ASSERT_FALSE(isSameOrigin("https://matrix.example.com", "matrix.example.com:80"));
}

void test_case_does_not_matter() {
    TEST_ASSERT_TRUE(isSameOrigin("http://matrixcontroller.local", "MatrixController.LOCAL"));
    TEST_ASSERT_TRUE(isSameOrigin("HTTP://MatrixController.local", "matrixcontroller.local"));
    TEST_ASSERT_TRUE(isSameOrigin("http://[fe80::ab]", "[FE80::AB]"));
}

void test_ipv6() {
    TEST_ASSERT_TRUE(isSameOrigin("http://[fe80::1]", "[fe80::1]"));
    TEST_ASSERT_TRUE(isSameOrigin("http://[fe80::1]", "[fe80::1]:80"));
    TEST_ASSERT_TRUE(isSameOrigin("http://[fe80::1]:8080", "[fe80::1]:8080"));
    TEST_ASSERT_FALSE(isSameOrigin("http://[fe80::1]:8080", "[fe80::1]"));
    TEST_ASSERT_FALSE(isSameOrigin("http://[fe80::1]", "[fe80::2]"));
    // The last group isn't a port
    TEST_ASSERT_FALSE(isSameOrigin("http://[fe80::1:80]", "[fe80::1]"));
}

void test_null_and_missing_values_are_foreign() {
    TEST_ASSERT_FALSE(isSameOrigin("null", "matrixcontroller.local"));
    TEST_ASSERT_FALSE(isSameOrigin("null", "null"));
    TEST_ASSERT_FALSE(isSameOrigin("", "matrixcontroller.local"));
    TEST_ASSERT_FALSE(isSameOrigin("http://matrixcontroller.local", ""));
    TEST_ASSERT_FALSE(isSameOrigin("", ""));
    TEST_ASSERT_FALSE(isSameOrigin("http://", ""));
}

void test_malformed_origins_are_foreign() {
    TEST_ASSERT_FALSE(isSameOrigin("matrixcontroller.local", "matrixcontroller.local"));
    TEST_ASSERT_FALSE(isSameOrigin("http:matrixcontroller.local", "matrixcontroller.local"));
    TEST_ASSERT_FALSE(isSameOrigin("file://matrixcontroller.local", "matrixcontroller.local"));
    TEST_ASSERT_FALSE(isSameOrigin("http://matrixcontroller.local/", "matrixcontroller.local"));
    TEST_ASSERT_FALSE(isSameOrigin("http://matrixcontroller.local@example.com", "matrixcontroller.local"));
    TEST_ASSERT_FALSE(isSameOrigin("http://matrixcontroller.local http://example.com", "matrixcontroller.local"));
    TEST_ASSERT_FALSE(isSameOrigin("http://:80", ":80"));
    TEST_ASSERT_FALSE(isSameOrigin("http://[fe80::1", "[fe80::1"));
    TEST_ASSERT_FALSE(isSameOrigin("http://[fe80::1]x", "[fe80::1]"));
}

void test_malformed_ports_are_foreign() {
    TEST_ASSERT_FALSE(isSameOrigin("http://192.168.1.5:", "192.168.1.5"));
    TEST_ASSERT_FALSE(isSameOrigin("http://192.168.1.5:80a", "192.168.1.5"));
    TEST_ASSERT_FALSE(isSameOrigin("http://192.168.1.5:-80", "192.168.1.5"));
    // 80 more than 65536, and than 2^32
    TEST_ASSERT_FALSE(isSameOrigin("http://192.168.1.5:65616", "192.168.1.5"));
    TEST_ASSERT_FALSE(isSameOrigin("http://192.168.1.5:4294967376", "192.168.1.5"));
    TEST_ASSERT_FALSE(isSameOrigin("http://192.168.1.5", "192.168.1.5:http"));
    // Not even when both say the same
    TEST_ASSERT_FALSE(isSameOrigin("http://192.168.1.5:65616", "192.168.1.5:65616"));
    TEST_ASSERT_FALSE(isSameOrigin("http://192.168.1.5:", "192.168.1.5:"));
}

void test_only_changes_from_other_sites_are_refused() {
    constexpr const char* Board = "matrixcontroller.local";
    TEST_ASSERT_TRUE(isForeignChange(false, "http://example.com", Board));
    TEST_ASSERT_TRUE(isForeignChange(false, "null", Board));
    TEST_ASSERT_TRUE(isForeignChange(false, "", Board));
    TEST_ASSERT_FALSE(isForeignChange(false, "http://matrixcontroller.local", Board));
    // No Origin header: curl, scripts
    TEST_ASSERT_FALSE(isForeignChange(false, nullptr, Board));
    TEST_ASSERT_FALSE(isForeignChange(true, "http://example.com", Board));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_same_origin);
    RUN_TEST(test_different_host);
    RUN_TEST(test_a_host_that_only_starts_or_ends_the_same);
    RUN_TEST(test_different_port);
    RUN_TEST(test_default_ports);
    RUN_TEST(test_case_does_not_matter);
    RUN_TEST(test_ipv6);
    RUN_TEST(test_null_and_missing_values_are_foreign);
    RUN_TEST(test_malformed_origins_are_foreign);
    RUN_TEST(test_malformed_ports_are_foreign);
    RUN_TEST(test_only_changes_from_other_sites_are_refused);
    return UNITY_END();
}
