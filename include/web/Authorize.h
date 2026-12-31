#pragma once

#ifndef _WEBAUTHORIZE_h
#define _WEBAUTHORIZE_h

#include <ESPAsyncWebServer.h>
#include "ota/UpdatePassword.h"

/// A request turned down: the HTTP status and why. status 0 when it wasn't.
struct Refusal {
    int status;
    const char* message;
};

Refusal passwordRefusal(UpdatePassword::Result result);
/// Checks the update password in the request's X-Update-Password header. It's needed for everything that
/// changes what the board runs: its firmware and its apps.
Refusal checkPassword(AsyncWebServerRequest* request);
/// Answers the request and returns false unless it carries the right update password.
bool authorize(AsyncWebServerRequest* request);

#endif
