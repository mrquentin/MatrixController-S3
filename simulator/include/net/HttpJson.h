#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
constexpr int HTTP_CODE_OK = 200;
struct HttpOptions { uint32_t timeoutMs; };
inline String urlEncode(const char* city) { return city; }
int fetchJson(const String& url, JsonDocument& doc, JsonDocument* filter = nullptr);
int postJson(const String&, const String&, JsonDocument&, JsonDocument*, HttpOptions);
