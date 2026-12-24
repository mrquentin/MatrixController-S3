#pragma once

#ifndef _PERIODICTASK_h
#define _PERIODICTASK_h

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <Ticker.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

/// Runs a job on its own FreeRTOS task, again and again at an interval, while enabled.
/// Meant for apps that fetch network data: the job may block as long as it needs
/// (DNS, TLS, slow servers) without stalling the display or the web server.
///
/// Enabling runs the job right away, then every interval. Disabling lets a running job
/// finish and then pauses. If there isn't enough memory for the task, creating it is tried again
/// until it works. All methods are safe to call from any task.
class PeriodicTask {
public:
    using Job = std::function<void()>;

    /// stackSize is in bytes; HTTPS requests need about 8 KB or more.
    PeriodicTask(const char* name, uint32_t stackSize, Job job);

    void setEnabled(bool enabled);
    /// Time between the end of one run and the start of the next. Also applies to the wait that is
    /// underway: the job runs right away only if the new interval is already over. The job may call
    /// this itself, e.g. to retry sooner after an error.
    void setInterval(uint32_t intervalMs);
    /// Runs the job as soon as possible if enabled, without waiting for the interval.
    void runNow();

private:
    /// Makes the task look at the schedule again, creating the task if there is none yet.
    void wake();
    static void entry(void* self);
    [[noreturn]] void run();

    const char* _name;
    uint32_t _stackSize;
    Job _job;
    std::mutex _mutex;  // guards _handle and _retry
    TaskHandle_t _handle = nullptr;
    Ticker _retry;
    std::atomic<bool> _enabled{false};
    std::atomic<bool> _runRequested{false};
    std::atomic<uint32_t> _intervalMs{60000};
};

#endif
