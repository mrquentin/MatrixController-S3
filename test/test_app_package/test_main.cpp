#include <unity.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "apps/AppPackage.h"

namespace {
    using Bytes = std::vector<uint8_t>;

    const std::string Manifest = R"({"id":"demo","name":"Demo","version":"1.2.3","api":"1.0",
        "permissions":{"hosts":["api.example.com"],"lan":"host"},
        "schema":[{"key":"host","label":"Host","type":"text","maxLength":64}],"config":{"host":""}})";

    /// Adds a file to a tar archive, as Python's tarfile writes it
    void add(Bytes& tar, const char* name, const std::string& content, const char type = '0', const char* prefix = "") {
        char header[512] = {};
        snprintf(header, 100, "%s", name);
        snprintf(header + 124, 12, "%011o", static_cast<unsigned>(content.size()));
        header[156] = type;
        memcpy(header + 257, "ustar\0" "00", 8);
        snprintf(header + 345, 155, "%s", prefix);
        memset(header + 148, ' ', 8);
        unsigned sum = 0;
        for (const char c : header) sum += static_cast<unsigned char>(c);
        snprintf(header + 148, 8, "%06o", sum);
        tar.insert(tar.end(), header, header + 512);
        tar.insert(tar.end(), content.begin(), content.end());
        tar.resize((tar.size() + 511) / 512 * 512);
    }
    /// The smallest program that passes: a memory of one page
    const std::string Program("\0asm\1\0\0\0" "\5\3\1\0\1", 13);

    Bytes package(const std::string& manifest, const std::string& code = Program) {
        Bytes tar;
        add(tar, "manifest.json", manifest);
        add(tar, "app.wasm", code);
        tar.resize(tar.size() + 1024);
        return tar;
    }
    const char* read(const Bytes& tar, AppManifest& manifest, AppPackage::Code& code) {
        return AppPackage::read(tar.data(), tar.size(), manifest, code);
    }
    const char* problem(const Bytes& tar) {
        AppManifest manifest;
        AppPackage::Code code;
        return read(tar, manifest, code);
    }
    /// The manifest with a part of it replaced
    std::string with(const char* part, const char* replacement) {
        std::string text = Manifest;
        const size_t at = text.find(part);
        TEST_ASSERT_NOT_EQUAL(std::string::npos, at);
        return text.replace(at, strlen(part), replacement);
    }
}

void setUp() {}
void tearDown() {}

void test_reads_a_package() {
    AppManifest manifest;
    AppPackage::Code code;
    const Bytes tar = package(Manifest);
    TEST_ASSERT_NULL(read(tar, manifest, code));
    TEST_ASSERT_EQUAL_STRING("demo", manifest.id.c_str());
    TEST_ASSERT_EQUAL_STRING("1.2.3", manifest.version.c_str());
    TEST_ASSERT_EQUAL_STRING("host", manifest.permissions.lan.c_str());
    TEST_ASSERT_EQUAL(1, manifest.settings["schema"].size());
    TEST_ASSERT_EQUAL(Program.size(), code.size);
    TEST_ASSERT_EQUAL_MEMORY(Program.data(), code.data, code.size);
    // The manifest alone, from the start of the file
    TEST_ASSERT_NULL(AppPackage::readManifest(tar.data(), 1024, manifest));
}

void test_refuses_damaged_packages() {
    const Bytes tar = package(Manifest);
    for (const size_t size : {size_t{0}, size_t{1}, size_t{511}, size_t{512}, size_t{600}, size_t{1024}, size_t{1536}}) {
        TEST_ASSERT_NOT_NULL(problem(Bytes(tar.begin(), tar.begin() + size)));
    }
    // Every header byte counts towards the checksum, but what fills up the checksum's own field
    for (size_t i = 0; i < 512; i += 7) {
        if (i == 154) continue;
        Bytes damaged = tar;
        damaged[i] ^= 1;
        TEST_ASSERT_NOT_NULL(problem(damaged));
    }
    TEST_ASSERT_NOT_NULL(problem(Bytes(AppPackage::MaxSize + 512)));
}

void test_refuses_other_contents() {
    Bytes link;
    add(link, "manifest.json", Manifest);
    add(link, "app.wasm", "", '2');
    TEST_ASSERT_NOT_NULL(problem(link));
    Bytes folder;
    add(folder, "manifest.json", Manifest, '0', "..");
    add(folder, "app.wasm", Program);
    TEST_ASSERT_NOT_NULL(problem(folder));
    Bytes order;
    add(order, "app.wasm", Program);
    add(order, "manifest.json", Manifest);
    TEST_ASSERT_NOT_NULL(problem(order));
    Bytes more;
    add(more, "manifest.json", Manifest);
    add(more, "app.wasm", Program);
    add(more, "extra", "x");
    TEST_ASSERT_NOT_NULL(problem(more));
}

void test_refuses_invalid_manifests() {
    TEST_ASSERT_NULL(problem(package(Manifest)));
    const std::string manifests[] = {
        "", "[]", "{", with("\"demo\"", "\"../demo\""), with("\"demo\"", "\"Demo\""), with("\"demo\"", "\"\""), with("1.2.3", "1.2"), with("1.2.3", "1.2.3-beta"),
        with("\"1.0\"", "\"2.0\""), with("\"1.0\"", "\"1.1\""), with("\"1.0\"", "\"1\""), with("\"Demo\"", "\"\""), with("\"text\"", "\"password\""),
        with(",\"maxLength\":64", ""), with("api.example.com", "*.example.com"), with("api.example.com", "API.example.com"),
        with("\"lan\":\"host\"", "\"lan\":\"other\""),
        // An app may not bring the address that the user is asked for
        with("{\"host\":\"\"}", "{\"host\":\"192.168.1.1\"}"), with("{\"host\":\"\"}", "{}"),
    };
    for (const std::string& manifest : manifests) TEST_ASSERT_NOT_NULL_MESSAGE(problem(package(manifest)), manifest.c_str());
}

void test_refuses_programs_that_get_around_the_limits() {
    const auto with = [](const char* bytes, const size_t size) { return problem(package(Manifest, Program + std::string(bytes, size))); };
    TEST_ASSERT_NULL(with("\7\5\1\1x\0\0", 7));
    // A start function, and names that the runtime calls by itself
    TEST_ASSERT_NOT_NULL(with("\10\1\0", 3));
    TEST_ASSERT_NOT_NULL(with("\7\26\1\22__post_instantiate\0\0", 24));
    TEST_ASSERT_NOT_NULL(with("\7\25\1\21__wasm_call_ctors\0\0", 23));
    // Sections that don't fit
    TEST_ASSERT_NOT_NULL(with("\7\177", 2));
    TEST_ASSERT_NOT_NULL(with("\7\5\1\177x\0\0", 7));
    TEST_ASSERT_NOT_NULL(with("\7\377\377\377\377\377\377", 7));
    const std::string header("\0asm\1\0\0\0", 8);
    for (const std::string& program : {std::string(), std::string("nonsense"), header, header + std::string("\5\3\1\0\11", 5), header + std::string("\5\6\1\0\377\377\3\0", 8)}) {
        TEST_ASSERT_NOT_NULL(problem(package(Manifest, program)));
    }
}

void test_host_names() {
    for (const char* text : {"192.168.1.20", "  192.168.1.20\t", "http://192.168.1.20:10101/", "192.168.1.20/a:b"}) {
        TEST_ASSERT_EQUAL_STRING("192.168.1.20", AppPackage::hostName(text).c_str());
    }
    TEST_ASSERT_EQUAL_STRING("", AppPackage::hostName("  ").c_str());
}

void test_allows_only_the_listed_hosts() {
    AppPermissions permissions;
    permissions.hosts = {"api.example.com"};
    for (const char* url : {"https://api.example.com/", "https://api.example.com", "https://API.example.com/a?b=c", "https://api.example.com:443/"}) {
        TEST_ASSERT_TRUE_MESSAGE(permissions.allows(url, ""), url);
    }
    for (const char* url : {"http://api.example.com/", "https://example.com/", "https://api.example.com.evil.com/", "https://evil.com/api.example.com",
                            "https://api.example.com@evil.com/", "https://evil.com#api.example.com", "https://evil.com\\@api.example.com/", "https://api.example.com:22/",
                            "https://api.example.com:/", "https://api.example.com?x", "https://api.example.com /", "ftp://api.example.com/", "api.example.com", "", "https://",
                            "https:///", "https://192.168.1.1/"}) {
        TEST_ASSERT_FALSE_MESSAGE(permissions.allows(url, ""), url);
    }
}

void test_allows_the_host_that_the_user_typed() {
    AppPermissions permissions;
    TEST_ASSERT_FALSE(permissions.allows("http://192.168.1.20:10101/", "192.168.1.20"));
    permissions.lan = "host";
    TEST_ASSERT_TRUE(permissions.allows("http://192.168.1.20:10101/api", "192.168.1.20"));
    TEST_ASSERT_TRUE(permissions.allows("http://my-pc.local/", "My-PC.local"));
    TEST_ASSERT_FALSE(permissions.allows("http://192.168.1.2/", "192.168.1.20"));
    TEST_ASSERT_FALSE(permissions.allows("http://192.168.1.20@evil.com/", "192.168.1.20"));
    TEST_ASSERT_FALSE(permissions.allows("https://192.168.1.20/", "192.168.1.20"));
    TEST_ASSERT_FALSE(permissions.allows("http:///", ""));
}

void test_repository_names() {
    for (const char* text : {"owner/name", " owner/name ", "https://github.com/owner/name", "https://www.github.com/owner/name/", "github.com/owner/name.git",
                             "https://github.com/owner/name/tree/main/apps"}) {
        TEST_ASSERT_EQUAL_STRING("owner/name", AppPackage::repositoryName(text).c_str());
    }
    for (const char* text : {"", "owner", "/name", "owner/", "owner/..", "https://evil.com/owner/name", "own er/name", "owner/na me", "owner/name%2e", "../name"}) {
        TEST_ASSERT_EQUAL_STRING("", AppPackage::repositoryName(text).c_str());
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_reads_a_package);
    RUN_TEST(test_refuses_damaged_packages);
    RUN_TEST(test_refuses_other_contents);
    RUN_TEST(test_refuses_invalid_manifests);
    RUN_TEST(test_refuses_programs_that_get_around_the_limits);
    RUN_TEST(test_host_names);
    RUN_TEST(test_allows_only_the_listed_hosts);
    RUN_TEST(test_allows_the_host_that_the_user_typed);
    RUN_TEST(test_repository_names);
    return UNITY_END();
}
