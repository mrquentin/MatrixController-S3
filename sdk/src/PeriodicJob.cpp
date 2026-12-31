#include "matrix/PeriodicJob.h"

#include <utility>
#include "matrix/Clock.h"
#include "matrix/RunSchedule.h"

PeriodicJob* PeriodicJob::first = nullptr;

PeriodicJob::PeriodicJob(std::function<void()> job)
    : _job(std::move(job)), _lastRunMs(Clock::millis()), _next(first) {
    first = this;
}

PeriodicJob::~PeriodicJob() {
    for (PeriodicJob** link = &first; *link; link = &(*link)->_next) {
        if (*link != this) continue;
        *link = _next;
        return;
    }
}

void PeriodicJob::setEnabled(const bool enabled) {
    _enabled = enabled;
    if (enabled) runNow();
}

void PeriodicJob::done() {
    _running = false;
    _lastRunMs = Clock::millis();
}

void PeriodicJob::runDue(const uint32_t nowMs) {
    for (PeriodicJob* job = first; job; job = job->_next) {
        if (!job->_enabled || job->_running) continue;
        if (msUntilRun(nowMs, job->_lastRunMs, job->_intervalMs, job->_requested) > 0) continue;
        // Cleared before the job, so that a request made while it runs leads to another run
        job->_requested = false;
        job->_running = true;
        job->_job();
    }
}

void PeriodicJob::runAll() {
    for (PeriodicJob* job = first; job; job = job->_next) job->runNow();
}
