#pragma once

#ifndef _APPNETWORK_h
#define _APPNETWORK_h

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <ArduinoJson.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "apps/PsramJson.h"

/// Makes the installed apps' web requests, on tasks of its own. The tasks are created when first needed.
/// Requests that fail before they're sent are answered like any other.
class AppNetwork {
public:
    struct Answer {
        /// Who asked, see ask()
        uint32_t app;
        int32_t request;
        /// The HTTP status or a negative number, see Http::Done in the SDK
        int status;
        /// The answer, or nullptr unless status is 200
        std::unique_ptr<LimitedJson> content;
    };

    /// Whether the app may send a request to this URL
    using Allowed = std::function<bool(const std::string& url)>;

    /// Queues a request, as described in sdk/src/guest/Host.h, and returns its number. app is any number
    /// that stands for who asked. Returns 0 when it has too many requests underway already, which only an
    /// app with a mistake does.
    int32_t ask(uint32_t app, const char* request, size_t length, const Allowed& allowed);
    /// The answers that came in since the last call.
    std::vector<Answer> takeAnswers();
    /// Forgets the requests that this app is still waiting for. What's underway is dropped when it's done.
    void forget(uint32_t app);

private:
    // Two, so that a server that doesn't answer holds up at most itself: the app on the panel can
    // still fetch its data while the one before it waits for a timeout
    static constexpr int Workers = 2;
    static constexpr size_t MaxWaiting = 8;
    /// Of one app, answered or not
    static constexpr size_t MaxPerApp = 8;

    struct Request {
        uint32_t app;
        int32_t number;
        std::string url;
        std::string body;
        std::string filter;
        uint16_t timeoutMs;
    };

    static void entry(void* self);
    [[noreturn]] void run();
    static Answer send(const Request& request);
    void answer(Answer&& answer);
    /// How many of this app's requests and answers there are. Call with _mutex held.
    [[nodiscard]] size_t countOf(uint32_t app) const;
    /// Makes sure somebody takes the next request. Call with _mutex held.
    bool wakeWorker();

    std::mutex _mutex;
    std::deque<Request> _waiting;
    std::vector<uint32_t> _underway;  // the app of each, 0 once it's forgotten
    std::vector<Answer> _answers;
    TaskHandle_t _workers[Workers] = {};
    int _busy = 0;
    int32_t _lastNumber = 0;
};

#endif
