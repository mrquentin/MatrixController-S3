#include "apps/AppNetwork.h"

#include <algorithm>
#include <new>
#include <ArduinoJson.h>
#include "Log.h"
#include "apps/PsramJson.h"
#include "net/HttpJson.h"

namespace {
    // TLS handshakes need a deep stack
    constexpr uint32_t StackSize = 12 * 1024;
    // Core 0 runs WiFi and the web server, core 1 the Arduino loop that draws
    constexpr BaseType_t Core = 0;
    constexpr UBaseType_t Priority = 1;

    constexpr uint16_t MaxTimeoutMs = 30000;
    // What an app gets when its request can't be made. Below those of HTTPClient and HttpJson.h
    constexpr int NotAllowed = -110;
    constexpr int Refused = -111;
    /// How much memory an answer may take, once parsed and filtered
    constexpr size_t MaxAnswer = 400 * 1024;
}

int32_t AppNetwork::ask(const uint32_t app, const char* request, const size_t length, const Allowed& allowed) {
    JsonDocument doc(PsramJson::allocator());
    const bool readable = !deserializeJson(doc, request, length);

    Request next;
    next.app = app;
    next.url = doc["url"] | "";
    next.body = doc["body"] | "";
    if (!doc["filter"].isNull()) serializeMsgPack(doc["filter"], next.filter);
    next.timeoutMs = std::clamp<uint32_t>(doc["timeout"] | 0u, 1, MaxTimeoutMs);
    const bool permitted = readable && allowed(next.url);
    if (!permitted) LOGF("Apps: request to %s refused, the app has no permission for it\n", next.url.c_str());

    std::lock_guard lock(_mutex);
    if (countOf(app) >= MaxPerApp) return 0;
    next.number = ++_lastNumber;
    const int32_t number = next.number;
    if (!permitted) {
        _answers.push_back({app, number, NotAllowed, nullptr});
    } else if (_waiting.size() >= MaxWaiting) {
        _answers.push_back({app, number, Refused, nullptr});
    } else {
        _waiting.push_back(std::move(next));
        if (!wakeWorker()) {
            // The app tries again after its usual pause: memory may only be short for a moment
            LOGF("Apps: not enough memory for a request\n");
            _waiting.pop_back();
            _answers.push_back({app, number, Refused, nullptr});
        }
    }
    return number;
}

size_t AppNetwork::countOf(const uint32_t app) const {
    const auto isOurs = [app](const auto& entry) { return entry.app == app; };
    return std::count_if(_waiting.begin(), _waiting.end(), isOurs) + std::count_if(_answers.begin(), _answers.end(), isOurs) +
           std::count(_underway.begin(), _underway.end(), app);
}

bool AppNetwork::wakeWorker() {
    int running = 0;
    for (TaskHandle_t& worker : _workers) {
        if (!worker) {
            // Everyone else has a request already
            if (xTaskCreatePinnedToCore(entry, "apps-http", StackSize, this, Priority, &worker, Core) == pdPASS) return true;
            worker = nullptr;
            return running > 0;  // one of them takes it afterwards
        }
        ++running;
        if (_busy + static_cast<int>(_waiting.size()) <= running) break;
    }
    for (const TaskHandle_t worker : _workers) {
        if (worker) xTaskNotifyGive(worker);
    }
    return true;
}

std::vector<AppNetwork::Answer> AppNetwork::takeAnswers() {
    std::lock_guard lock(_mutex);
    std::vector<Answer> answers;
    answers.swap(_answers);
    return answers;
}

void AppNetwork::forget(const uint32_t app) {
    std::lock_guard lock(_mutex);
    const auto isOurs = [app](const auto& entry) { return entry.app == app; };
    _waiting.erase(std::remove_if(_waiting.begin(), _waiting.end(), isOurs), _waiting.end());
    _answers.erase(std::remove_if(_answers.begin(), _answers.end(), isOurs), _answers.end());
    std::replace(_underway.begin(), _underway.end(), app, uint32_t{0});
}

void AppNetwork::entry(void* self) {
    static_cast<AppNetwork*>(self)->run();
}

void AppNetwork::run() {
    for (;;) {
        Request request;
        bool found = false;
        {
            std::lock_guard lock(_mutex);
            if (!_waiting.empty()) {
                request = std::move(_waiting.front());
                _waiting.pop_front();
                _underway.push_back(request.app);
                ++_busy;
                found = true;
            }
        }
        if (found) {
            Answer result{request.app, request.number, Refused, nullptr};
            try {
                result = send(request);
            } catch (const std::bad_alloc&) {
                LOGF("Apps: not enough memory for the answer from %s\n", request.url.c_str());
            }
            answer(std::move(result));
        } else {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        }
    }
}

AppNetwork::Answer AppNetwork::send(const Request& request) {
    Answer answer{request.app, request.number, 0, nullptr};
    JsonDocument filter(PsramJson::allocator());
    if (!request.filter.empty()) deserializeMsgPack(filter, request.filter);
    const JsonDocument* wanted = request.filter.empty() ? nullptr : &filter;

    HttpOptions options;
    options.timeoutMs = request.timeoutMs;
    auto answered = std::make_unique<LimitedJson>(MaxAnswer);
    JsonDocument* doc = &answered->doc;
    const String url(request.url.c_str());
    if (request.body.empty()) {
        answer.status = fetchJson(url, *doc, wanted, options);
    } else {
        answer.status = postJson(url, String(request.body.c_str()), *doc, wanted, options);
    }
    if (answer.status == HTTP_CODE_OK) answer.content = std::move(answered);
    return answer;
}

void AppNetwork::answer(Answer&& answer) {
    std::lock_guard lock(_mutex);
    --_busy;
    auto entry = std::find(_underway.begin(), _underway.end(), answer.app);
    // Forgotten meanwhile
    if (entry == _underway.end()) entry = std::find(_underway.begin(), _underway.end(), uint32_t{0});
    const bool wanted = entry != _underway.end() && *entry != 0;
    if (entry != _underway.end()) _underway.erase(entry);
    if (wanted) _answers.push_back(std::move(answer));
}
