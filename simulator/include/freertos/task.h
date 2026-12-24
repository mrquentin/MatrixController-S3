#pragma once
#include "freertos/FreeRTOS.h"

// The FreeRTOS calls that src/apps/PeriodicTask.cpp makes, on simulated time (simulator/Tasks.cpp).
struct SimulatedTask;
using TaskHandle_t = SimulatedTask*;
BaseType_t xTaskCreatePinnedToCore(void (*entry)(void*), const char* name, uint32_t stackSize, void* argument,
                                   UBaseType_t priority, TaskHandle_t* handle, BaseType_t core);
void xTaskNotifyGive(TaskHandle_t task);
uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t wait);
void vTaskDelay(TickType_t wait);
