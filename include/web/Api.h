#pragma once

#ifndef _WEBAPI_h
#define _WEBAPI_h

#include <ESPAsyncWebServer.h>
#include <ArduinoJson.h>

/// Answers for the JSON API. Errors look like {"result": "error", "details": "..."}, which the web UI
/// shows as they are.
void sendJson(AsyncWebServerRequest* request, const JsonDocument& doc, int status = 200);
/// {"result": "success"}
void sendOk(AsyncWebServerRequest* request, int status = 200);
void sendError(AsyncWebServerRequest* request, int status, const char* details);

/// Refuses every request that could change something when it comes from another site's page: the API has
/// no login, so any page opened on the home network could otherwise use it. Covers all routes, but only
/// those added after it, since the first handler that wants a request gets it. Call it before any other.
///
/// GET requests always pass, so nothing may change a setting on one. Add routes with a JSON body with
/// server.on(uri, HTTP_POST, ...): a plain AsyncCallbackJsonWebHandler also runs on GET, without a body.
void refuseForeignPages(AsyncWebServer& server);

#endif
