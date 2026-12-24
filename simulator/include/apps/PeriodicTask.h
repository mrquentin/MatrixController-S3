#pragma once
#include <functional>
#include <vector>

// Cooperative browser scheduler. Jobs consume local fixtures, so never block.
class PeriodicTask {
public:
    PeriodicTask(const char*, uint32_t, std::function<void()> job) : job(job) {
        tasks().push_back(this);
    }
    void setEnabled(bool value) { enabled = value; runNow(); }
    void setInterval(uint32_t ms) { interval = ms; }
    void runNow() { pending = true; }

    static void tick(uint32_t now, bool changed) {
        for (auto* task : tasks()) {
            if (task->enabled && (changed || task->pending || now - task->last >= task->interval)) {
                task->pending = false;
                task->last = now;
                task->job();
            }
        }
    }
private:
    static std::vector<PeriodicTask*>& tasks() {
        static std::vector<PeriodicTask*> list;
        return list;
    }
    std::function<void()> job;
    uint32_t interval = 0, last = 0;
    bool enabled = false, pending = false;
};
