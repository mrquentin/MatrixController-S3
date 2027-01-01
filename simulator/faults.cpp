// The network and storage problems chosen on the simulator page.
#include "faults.h"

#include <emscripten.h>
#include <freertos/task.h>
#include "net/HttpJson.h"

namespace {
    // Numbered like the choices in ui/simulator/Faults.svelte
    enum class Reply { Ok, HttpError, Timeout, Unreachable, CityNotFound, ForecastUnavailable, NoSession };
    uint32_t latency = 0;
    Reply weatherReply = Reply::Ok;
    Reply raceReply = Reply::Ok;

    // From the board's HTTPClient.h; src/net/HttpJson.cpp returns them as they are
    constexpr int ConnectionRefused = -1;
    constexpr int ReadTimeout = -11;
}

bool networkAnswers(const Service service, const String& url, const uint32_t timeoutMs, int& status) {
    // Decided when the request is sent, whatever is chosen while it is on its way
    const bool geocoding = url.find("geocoding-api.") != String::npos;
    const Reply reply = service == Service::Weather ? weatherReply : service == Service::Race ? raceReply : Reply::Ok;
    const bool late = reply == Reply::Timeout || latency > timeoutMs;
    vTaskDelay(late ? timeoutMs : latency);

    status = reply == Reply::Unreachable ? ConnectionRefused
             : late                      ? ReadTimeout
             : reply == Reply::HttpError ? 500
                                         : HTTP_CODE_OK;
    if (status != HTTP_CODE_OK || reply == Reply::NoSession) return false;
    return reply != (geocoding ? Reply::CityNotFound : Reply::ForecastUnavailable);
}

extern "C" EMSCRIPTEN_KEEPALIVE void setFaults(uint32_t latencyMs, int weather, int race, int storage) {
    latency = latencyMs;
    weatherReply = static_cast<Reply>(weather);
    raceReply = static_cast<Reply>(race);
    storageFault = static_cast<StorageFault>(storage);
}
