#include "web/Origin.h"

#include <algorithm>
#include <cstdint>

namespace {
    struct Address {
        std::string_view host;
        uint32_t port;
    };

    char toLower(const char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }

    bool equalIgnoringCase(const std::string_view a, const std::string_view b) {
        return a.size() == b.size() &&
               std::equal(a.begin(), a.end(), b.begin(), [](const char x, const char y) { return toLower(x) == toLower(y); });
    }

    /// Removes prefix from the start of text. Returns false if it doesn't start with it.
    bool skipPrefix(std::string_view& text, const std::string_view prefix) {
        if (!equalIgnoringCase(text.substr(0, prefix.size()), prefix)) return false;
        text.remove_prefix(prefix.size());
        return true;
    }

    /// Reads "host", "host:port" or "[::1]:port". Returns false if it isn't one.
    bool parseAddress(const std::string_view text, const uint32_t defaultPort, Address& out) {
        // The colons inside an IPv6 address's brackets don't start the port
        const size_t bracket = text.substr(0, 1) == "[" ? text.find(']') : 0;
        if (bracket == std::string_view::npos) return false;
        const size_t colon = text.find(':', bracket);

        out.host = text.substr(0, colon);
        out.port = defaultPort;
        if (out.host.empty()) return false;
        if (colon == std::string_view::npos) return true;

        const std::string_view digits = text.substr(colon + 1);
        if (digits.empty() || digits.size() > 5) return false;
        out.port = 0;
        for (const char c : digits) {
            if (c < '0' || c > '9') return false;
            out.port = out.port * 10 + static_cast<uint32_t>(c - '0');
        }
        return out.port <= UINT16_MAX;
    }
}

bool isSameOrigin(std::string_view origin, const std::string_view host) {
    uint32_t defaultPort;
    if (skipPrefix(origin, "http://")) {
        defaultPort = 80;
    } else if (skipPrefix(origin, "https://")) {
        defaultPort = 443;
    } else {
        return false;
    }

    Address page;
    Address board;
    return parseAddress(origin, defaultPort, page) && parseAddress(host, defaultPort, board) &&
           page.port == board.port && equalIgnoringCase(page.host, board.host);
}

bool isForeignChange(const bool readOnly, const char* origin, const std::string_view host) {
    return !readOnly && origin && !isSameOrigin(origin, host);
}
