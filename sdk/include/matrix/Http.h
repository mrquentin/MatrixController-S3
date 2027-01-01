#pragma once

#ifndef _MATRIX_HTTP_h
#define _MATRIX_HTTP_h

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <ArduinoJson.h>
#include "matrix/Json.h"

/// Requests to web services. The controller makes them in the background and calls back between frames,
/// so nothing here ever waits. It only reaches the hosts the app lists in its app.json.
namespace Http {
    constexpr int Ok = 200;
    constexpr uint16_t DefaultTimeoutMs = 10000;

    /// Gets the HTTP status, or a negative number when there was no usable answer. answer is null
    /// unless it's Ok. Always called exactly once, never from within the call that made the request.
    using Done = std::function<void(int status, const Json& answer)>;

    /// GETs JSON. filter, if given, keeps only the fields it lists (see ArduinoJson's
    /// DeserializationOption::Filter). The controller applies it while the answer comes in, so the rest
    /// takes no memory: use one for anything but small answers.
    void getJson(const std::string& url, Done done, const JsonDocument* filter = nullptr,
                 uint16_t timeoutMs = DefaultTimeoutMs);
    /// Same, but POSTs body as JSON, e.g. a GraphQL query.
    void postJson(const std::string& url, const JsonDocument& body, Done done, const JsonDocument* filter = nullptr,
                  uint16_t timeoutMs = DefaultTimeoutMs);

    /// Percent-encodes text for use in a URL query parameter.
    std::string urlEncode(std::string_view text);
}

#endif
