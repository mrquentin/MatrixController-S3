#pragma once

// All the real PeriodicTask.h needs from FreeRTOS. simulator/Tasks.cpp defines the task.
struct SimulatedTask;
using TaskHandle_t = SimulatedTask*;
