#pragma once

#ifndef _MATRIX_PERIODICJOB_h
#define _MATRIX_PERIODICJOB_h

#include <cstdint>
#include <functional>

/// Runs a job again and again at an interval while enabled, for apps that fetch data. The job starts a
/// request (see Http.h) and returns; call done() once everything it started is over, also after an error.
///
/// Enabling runs the job right away, then every interval. Disabling lets a running job finish and then
/// pauses.
class PeriodicJob {
public:
    explicit PeriodicJob(std::function<void()> job);
    ~PeriodicJob();
    PeriodicJob(const PeriodicJob&) = delete;
    PeriodicJob& operator=(const PeriodicJob&) = delete;

    void setEnabled(bool enabled);
    /// Time between the end of one run and the start of the next. Also applies to the wait that is
    /// underway: the job runs right away only if the new interval is already over.
    void setInterval(uint32_t intervalMs) { _intervalMs = intervalMs; }
    /// Runs the job as soon as possible if enabled, without waiting for the interval. During a run,
    /// another one follows it.
    void runNow() { _requested = true; }
    void done();

    /// For the SDK: starts the jobs that are due.
    static void runDue(uint32_t nowMs);
    /// For the SDK: runs every enabled job again.
    static void runAll();

private:
    std::function<void()> _job;
    bool _enabled = false;
    bool _requested = false;
    bool _running = false;
    uint32_t _lastRunMs = 0;
    uint32_t _intervalMs = 60000;
    PeriodicJob* _next = nullptr;
    static PeriodicJob* first;
};

#endif
