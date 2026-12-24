#include "apps/PeriodicTask.h"

#include <Arduino.h>
#include <utility>
#include "Log.h"
#include "apps/RunSchedule.h"

namespace {
    // Core 0 runs WiFi and the web server, core 1 the Arduino loop that draws
    constexpr BaseType_t TaskCore = 0;
    constexpr UBaseType_t TaskPriority = 1;
    constexpr uint32_t CreateRetryMs = 10000;
}

PeriodicTask::PeriodicTask(const char* name, const uint32_t stackSize, Job job)
    : _name(name), _stackSize(stackSize), _job(std::move(job)) {}

void PeriodicTask::setEnabled(const bool enabled) {
    _enabled = enabled;
    // A disabled task notices by itself when its wait ends
    if (enabled) runNow();
}

void PeriodicTask::setInterval(const uint32_t intervalMs) {
    // Enabling starts with a run, so only a task that is enabled has a wait to change
    if (_intervalMs.exchange(intervalMs) != intervalMs && _enabled) wake();
}

void PeriodicTask::runNow() {
    _runRequested = true;
    wake();
}

void PeriodicTask::wake() {
    std::lock_guard lock(_mutex);
    if (_handle) {
        xTaskNotifyGive(_handle);
        return;
    }

    // Created on first use, so apps that are never shown don't cost a task stack
    if (!_enabled) return;
    if (xTaskCreatePinnedToCore(entry, _name, _stackSize, this, TaskPriority, &_handle, TaskCore) == pdPASS) {
        _retry.detach();
        return;
    }
    _handle = nullptr;
    if (_retry.active()) return;
    // Nothing else would start the task until the app is switched, so keep trying: memory may
    // only be short for a moment, e.g. while an HTTPS request runs
    LOGF("Not enough memory for the %s task, trying again every %u s\n", _name,
         static_cast<unsigned>(CreateRetryMs / 1000));
    _retry.attach_ms(CreateRetryMs, +[](PeriodicTask* self) { self->wake(); }, this);
}

void PeriodicTask::entry(void* self) {
    static_cast<PeriodicTask*>(self)->run();
}

void PeriodicTask::run() {
    uint32_t lastRunMs = millis();
    for (;;) {
        // The request is cleared before the job, so one made while it runs leads to another run
        if (_enabled && msUntilRun(millis(), lastRunMs, _intervalMs, _runRequested.exchange(false)) == 0) {
            _job();
            lastRunMs = millis();
        }

        // Being woken early only means the schedule may have changed: the loop looks at it again.
        // Not pdMS_TO_TICKS, which overflows for waits over 71 minutes
        const TickType_t wait = _enabled
            ? msUntilRun(millis(), lastRunMs, _intervalMs, _runRequested) / portTICK_PERIOD_MS
            : portMAX_DELAY;
        ulTaskNotifyTake(pdTRUE, wait);
    }
}
