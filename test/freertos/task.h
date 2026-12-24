#pragma once

#include "FreeRTOS.h"

using TaskHandle_t = void*;
using TaskFunction_t = void (*)(void*);

BaseType_t xTaskCreatePinnedToCore(TaskFunction_t entry, const char* name, uint32_t stackSize, void* parameter,
                                   UBaseType_t priority, TaskHandle_t* handle, BaseType_t core);
void xTaskNotifyGive(TaskHandle_t task);
uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t wait);
