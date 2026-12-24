#include "Tasks.h"

#include <emscripten.h>
#include <emscripten/stack.h>
#include <memory>
#include <vector>
#include <Arduino.h>
#include "apps/PeriodicTask.h"

// FreeRTOS tasks for a browser, which has no thread to block, so that the board's own
// PeriodicTask.cpp runs here. runTasks() gives each task whose wait is over its turn between frames.
//
// A task leaves in the middle of a blocking call with Asyncify, which saves its WebAssembly frames
// in SimulatedTask::frames and puts them back when the wait is over. Only the task is unwound, so
// frame() stays an ordinary call. Emscripten's fibers unwind their caller too, which would lose
// frame()'s result, JSPI only resumes once the page's script has returned, and threads need HTTP
// headers that a file:// page doesn't have.

struct SimulatedTask {
    std::string_view name;
    void (*entry)(void*);
    void* argument;

    bool started = false;
    bool notifiable = false;  // whether a notification ends the wait
    uint32_t notifications = 0;
    uint32_t sinceMs = 0;
    TickType_t wait = 0;

    // Asyncify's own layout: the next free byte and the end of the space for frames
    struct { char* next; char* end; } frames{saved, saved + sizeof(saved)};
    uintptr_t stackPointer = reinterpret_cast<uintptr_t>(stack + sizeof(stack));
    char saved[8 * 1024];
    alignas(16) char stack[64 * 1024];

    [[nodiscard]] bool ready() const {
        return !started || (notifiable && notifications > 0) ||
               (wait != portMAX_DELAY && millis() - sinceMs >= wait);
    }
};

namespace {
    std::vector<std::unique_ptr<SimulatedTask>> tasks;
    SimulatedTask* current = nullptr;
}

// The switches are JavaScript: Asyncify must not instrument them, and the optimizer could merge
// C++ ones into functions that it has to.
EM_JS_DEPS(tasks, "$stackSave,$stackRestore")
EM_JS(void, enterTask, (SimulatedTask* task, void* frames, uintptr_t stackPointer, bool resume), {
    const caller = stackSave();
    stackRestore(stackPointer);
    leaveTask.resuming = resume;
    if (resume) _asyncify_start_rewind(frames);
    _taskMain(task);  // returns at the task's next wait
    _asyncify_stop_unwind();
    stackRestore(caller);
})
// Called again when the task resumes, to end the rewind
EM_JS(void, leaveTask, (void* frames), {
    if (leaveTask.resuming) _asyncify_stop_rewind();
    else _asyncify_start_unwind(frames);
    leaveTask.resuming = false;
})

extern "C" EMSCRIPTEN_KEEPALIVE void taskMain(SimulatedTask* task) { task->entry(task->argument); }

static void suspend(const TickType_t wait, const bool notifiable) {
    current->sinceMs = millis();
    current->wait = wait;
    current->notifiable = notifiable;
    current->stackPointer = emscripten_stack_get_current();
    leaveTask(&current->frames);
}

BaseType_t xTaskCreatePinnedToCore(void (*entry)(void*), const char* name, uint32_t, void* argument, UBaseType_t,
                                   TaskHandle_t* handle, BaseType_t) {
    auto task = std::make_unique<SimulatedTask>();
    task->name = name;
    task->entry = entry;
    task->argument = argument;
    *handle = task.get();
    tasks.push_back(std::move(task));
    return pdTRUE;
}

void xTaskNotifyGive(const TaskHandle_t task) {
    ++task->notifications;
}

uint32_t ulTaskNotifyTake(BaseType_t, const TickType_t wait) {
    if (current->notifications == 0 && wait > 0) suspend(wait, true);
    const uint32_t count = current->notifications;
    current->notifications = 0;
    return count;
}

void vTaskDelay(const TickType_t wait) {
    if (wait > 0) suspend(wait, false);
}

void runTasks() {
    // Not a range-based loop: a job may start another task, which moves the vector
    for (size_t i = 0; i < tasks.size(); ++i) {
        auto* const task = tasks[i].get();
        while (task->ready()) {
            current = task;
            const bool resume = task->started;
            task->started = true;
            enterTask(current, &current->frames, current->stackPointer, resume);
        }
    }
}

void refreshTask(const std::string_view name) {
    for (const auto& task : tasks) {
        // A task that hasn't started is about to run anyway. PeriodicTask passes itself as the argument
        if (task->name == name && task->started) static_cast<PeriodicTask*>(task->argument)->runNow();
    }
}
