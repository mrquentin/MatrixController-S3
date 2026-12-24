#pragma once

#include <cstdint>

/// The little of FreeRTOS that PeriodicTask uses, at the board's tick rate. test_periodic_task defines
/// the functions.
using BaseType_t = int;
using UBaseType_t = unsigned;
using TickType_t = uint32_t;
constexpr BaseType_t pdPASS = 1;
constexpr BaseType_t pdTRUE = 1;
constexpr TickType_t portMAX_DELAY = UINT32_MAX;
constexpr TickType_t portTICK_PERIOD_MS = 1;
