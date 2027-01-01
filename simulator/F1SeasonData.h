#pragma once
#include "net/HttpJson.h"

/// Whether the F1 app asks for this between sessions: coming sessions, standings, results or the track's weather.
bool isSeasonRequest(const String& url);

/// Answers such a request with sample data, or with the real thing for shot.mjs --internet. Returns the HTTP status.
int seasonResponse(const String& url, JsonDocument& doc, const JsonDocument* filter);
