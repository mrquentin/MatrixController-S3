#pragma once

#include <ArduinoJson.h>
#include <functional>
#include <string>
#include <utility>
#include "matrix/Clock.h"
#include "matrix/Http.h"

// Stands in for the apps' background job and web requests, so F1App and WeatherApp run in tests.
// Include it before the app's .cpp file: this is the real header's include guard
#define _MATRIX_PERIODICJOB_h

/// Runs its job when the test says so.
class PeriodicJob {
public:
    explicit PeriodicJob(std::function<void()> job) : _job(std::move(job)) { latest = this; }
    void setEnabled(const bool on) { enabled = on; }
    void setInterval(const uint32_t ms) { interval = ms; }
    void runNow() {}
    void done() { running = false; }
    void run() {
        running = true;
        _job();
    }

    bool enabled = false;
    /// False once the job said that it's done. A job that never does wouldn't run again
    bool running = false;
    uint32_t interval = 0;
    /// The job of the app created last
    static inline PeriodicJob* latest = nullptr;

private:
    std::function<void()> _job;
};

/// Answers the apps' requests: fills in the document and returns the HTTP status.
inline std::function<int(const std::string& url, JsonDocument& doc)> answerRequest;
/// What the last postJson() sent
inline std::string lastPayload;

namespace Http {
    inline void getJson(const std::string& url, Done done, const JsonDocument*, uint16_t) {
        JsonDocument doc;
        const int status = answerRequest(url, doc);
        done(status, Json(doc.as<JsonVariantConst>()));
    }
    inline void postJson(const std::string& url, const JsonDocument& body, Done done, const JsonDocument*, uint16_t) {
        lastPayload.clear();
        serializeJson(body, lastPayload);
        JsonDocument doc;
        const int status = answerRequest(url, doc);
        done(status, Json(doc.as<JsonVariantConst>()));
    }
    inline std::string urlEncode(const std::string_view text) { return std::string(text); }
}
