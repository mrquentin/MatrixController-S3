#include "Tasks.h"

#include <memory>
#include <utility>
#include <vector>
#include "apps/PeriodicTask.h"

// Implements the board's own PeriodicTask.h for a browser, which has no thread to block: runTasks()
// calls the jobs between frames, at the times the FreeRTOS loop in src/apps/PeriodicTask.cpp would.
// The compiler only checks the declarations: a change to that loop has to be made here as well.

struct SimulatedTask {
    std::string_view name;
    void (*entry)(void*);
    void* self;
    uint32_t lastMs = 0;
    uint32_t waitMs = 0;
    bool notified = true;  // a new task starts with a run
};

namespace {
    constexpr uint32_t Forever = UINT32_MAX;
    std::vector<std::unique_ptr<SimulatedTask>> tasks;
}

PeriodicTask::PeriodicTask(const char* name, const uint32_t stackSize, Job job)
    : _name(name), _stackSize(stackSize), _job(std::move(job)) {}

void PeriodicTask::setEnabled(const bool enabled) {
    _enabled = enabled;
    if (enabled && !_handle) {
        tasks.push_back(std::make_unique<SimulatedTask>(SimulatedTask{_name, entry, this}));
        _handle = tasks.back().get();
        return;
    }
    runNow();
}

void PeriodicTask::setInterval(const uint32_t intervalMs) {
    _intervalMs = intervalMs;
}

void PeriodicTask::runNow() {
    if (_handle) _handle->notified = true;
}

// One turn of the board's endless run() loop
void PeriodicTask::entry(void* self) {
    auto& task = *static_cast<PeriodicTask*>(self);
    if (task._enabled) task._job();
    task._handle->waitMs = task._enabled ? task._intervalMs.load() : Forever;
}

void runTasks(const uint32_t now) {
    // Not a range-based loop: a job may start another task, which moves the vector
    for (size_t i = 0; i < tasks.size(); ++i) {
        auto* const task = tasks[i].get();
        if (!task->notified && now - task->lastMs < task->waitMs) continue;
        task->notified = false;
        task->lastMs = now;
        task->entry(task->self);
    }
}

void refreshTask(const std::string_view name) {
    for (const auto& task : tasks) {
        if (task->name == name) task->notified = true;
    }
}
