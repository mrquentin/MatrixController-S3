#include "web/Authorize.h"

#include "web/Api.h"

namespace {
    // Also in the web UI (UPDATE_PASSWORD_HEADER in ui/src/lib/config.ts)
    constexpr const char* PasswordHeader = "X-Update-Password";
}

Refusal passwordRefusal(const UpdatePassword::Result result) {
    switch (result) {
        case UpdatePassword::Result::Ok: return {0, nullptr};
        case UpdatePassword::Result::NotSet: return {409, "Set an update password first"};
        case UpdatePassword::Result::LockedOut: return {429, "Too many wrong passwords, try again in a minute"};
        case UpdatePassword::Result::Wrong: break;
    }
    return {401, "Wrong update password"};
}

Refusal checkPassword(AsyncWebServerRequest* request) {
    return passwordRefusal(UpdatePassword::check(request->header(PasswordHeader).c_str()));
}

bool authorize(AsyncWebServerRequest* request) {
    const Refusal refusal = checkPassword(request);
    if (refusal.status) sendError(request, refusal.status, refusal.message);
    return !refusal.status;
}
