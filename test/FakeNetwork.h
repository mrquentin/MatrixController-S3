#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <functional>
#include <utility>

// Stands in for the apps' background task and HTTP requests, so F1App and WeatherApp run in tests.
// Include it before the app's .cpp file: these are the real headers' include guards
#define _PERIODICTASK_h
#define _HTTPJSON_h

/// Runs its job when the test says so.
class PeriodicTask {
public:
    PeriodicTask(const char*, uint32_t, std::function<void()> job) : _job(std::move(job)) { latest = this; }
    void setEnabled(const bool on) { enabled = on; }
    void setInterval(const uint32_t ms) { interval = ms; }
    void runNow() {}
    void run() const { _job(); }

    bool enabled = false;
    uint32_t interval = 0;
    /// The task of the app created last
    static inline PeriodicTask* latest = nullptr;

private:
    std::function<void()> _job;
};

constexpr int HTTP_CODE_OK = 200;
struct HttpOptions { uint16_t timeoutMs = 0; };

/// Answers the apps' requests: fills in the document and returns the HTTP status.
inline std::function<int(const String& url, JsonDocument& doc)> answerRequest;

inline int fetchJson(const String& url, JsonDocument& doc, const JsonDocument* = nullptr) {
    return answerRequest(url, doc);
}
/// What the last postJson() sent
inline String lastPayload;
inline int postJson(const String& url, const String& payload, JsonDocument& doc, const JsonDocument*, const HttpOptions&) {
    lastPayload = payload;
    return answerRequest(url, doc);
}
inline String urlEncode(const char* text) { return text; }
