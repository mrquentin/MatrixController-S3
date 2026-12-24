#pragma once
#include <Arduino.h>

// Nothing can reach the simulated board, so its routes aren't added (see boot.cpp)
class AsyncWebServerRequest;
struct AsyncWebServer {
    explicit AsyncWebServer(int) {}
    void begin() {}
};
