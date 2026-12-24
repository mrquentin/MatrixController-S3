#pragma once
#include <Arduino.h>

/// Waits for the simulated network like a real request would. Returns whether the sample answer
/// should be filled in; if not, status and an empty document are the whole answer.
bool networkAnswers(const String& url, uint32_t timeoutMs, int& status);
