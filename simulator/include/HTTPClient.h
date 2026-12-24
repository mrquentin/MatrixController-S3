#pragma once
#include <WiFiClient.h>

constexpr int HTTP_CODE_OK = 200;

// Only declared: HttpRequest is never used here, so linking fails if an app starts using it
class HTTPClient {
public:
    WiFiClient* getStreamPtr();
    int getSize();
    void end();
};
