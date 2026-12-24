#pragma once
#include <Arduino.h>

enum class Service { Weather, Race };

/// What goes wrong when the firmware saves a file.
enum class StorageFault : uint8_t { None, OpenFails, Full };
extern StorageFault storageFault;

/// Waits for the simulated network like a real request would. Returns whether the sample answer
/// should be filled in; if not, status and an empty document are the whole answer.
bool networkAnswers(Service service, const String& url, uint32_t timeoutMs, int& status);
