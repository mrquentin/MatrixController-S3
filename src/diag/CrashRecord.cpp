#include "diag/CrashRecord.h"

#include <Arduino.h>
#include <cstdio>
#include <cstring>
#include <esp_debug_helpers.h>
#include <esp_private/panic_internal.h>
#include <esp_spi_flash.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/xtensa_context.h>
#include <soc/soc_memory_layout.h>

namespace {
    constexpr uint32_t Marker = 0x44494147;  // "DIAG"
    constexpr int MaxDepth = 24;

    // Each part counts once its marker is set, which is last
    RTC_NOINIT_ATTR struct {
        uint32_t marker;
        CrashRecord::Vitals vitals;
    } alive;

    RTC_NOINIT_ATTR struct {
        uint32_t marker;
        char text[64];
    } noted;

    RTC_NOINIT_ATTR struct {
        uint32_t marker;
        int32_t core;
        uint32_t depth;
        uint32_t backtrace[MaxDepth];
        char what[96];
        char task[20];
        char otherTask[20];
    } crash;

    // Whether the crash's place is known already: from the watchdog, whose own panic is only about itself
    DRAM_ATTR bool located = false;
    DRAM_ATTR bool described = false;

    // ---- While crashing. The flash may be out of reach then, so all of this is in RAM, and so is what it uses ----

    /// Not strncpy(), which may be in flash
    void IRAM_ATTR copy(char* target, const size_t size, const char* text) {
        size_t i = 0;
        for (; text && i + 1 < size && text[i]; ++i) target[i] = text[i];
        target[i] = '\0';
    }

    uint32_t IRAM_ATTR codeAddress(const uint32_t pc) {
        // The top two bits of a return address are about the register window, and it's after the call
        return ((pc & 0x80000000) ? (pc & 0x3FFFFFFF) | 0x40000000 : pc) - 3;
    }

    /// Like esp_backtrace_print_from_frame()
    void IRAM_ATTR locate(const void* stackFrame) {
        crash.core = xPortGetCoreID();
        crash.depth = 0;
        crash.task[0] = crash.otherTask[0] = '\0';
        if (spi_flash_cache_enabled()) {
            const TaskHandle_t task = xTaskGetCurrentTaskHandleForCPU(crash.core);
            const TaskHandle_t other = xTaskGetCurrentTaskHandleForCPU(1 - crash.core);
            if (task) copy(crash.task, sizeof(crash.task), pcTaskGetName(task));
            if (other) copy(crash.otherTask, sizeof(crash.otherTask), pcTaskGetName(other));
        }
        if (!stackFrame) return;
        const auto* registers = static_cast<const XtExcFrame*>(stackFrame);
        esp_backtrace_frame_t frame{};
        frame.pc = registers->pc;
        frame.sp = registers->a1;
        frame.next_pc = registers->a0;
        frame.exc_frame = registers;
        crash.backtrace[crash.depth++] = codeAddress(frame.pc);
        // The first may be wherever a bad pointer led, its caller is what matters then
        bool intact = esp_stack_ptr_is_sane(frame.sp);
        while (intact && frame.next_pc != 0 && crash.depth < MaxDepth) {
            intact = esp_backtrace_get_next_frame(&frame);
            crash.backtrace[crash.depth++] = codeAddress(frame.pc);
        }
    }
}

extern "C" {
    void __real_esp_panic_handler(panic_info_t* info);
    [[noreturn]] void __real_panic_abort(const char* details);

    /// abort(), failed assertions, uncaught exceptions and stack overflows: details says which
    [[noreturn]] void IRAM_ATTR __wrap_panic_abort(const char* details) {
        if (!described) copy(crash.what, sizeof(crash.what), details);
        described = true;
        __real_panic_abort(details);
    }

    /// Every crash ends up here, and then restarts the board
    void IRAM_ATTR __wrap_esp_panic_handler(panic_info_t* info) {
        if (!described) copy(crash.what, sizeof(crash.what), info->reason);
        if (!located) locate(info->frame);
        located = described = true;
        crash.marker = Marker;
        __real_esp_panic_handler(info);
    }

    /// Called by the task watchdog, in its interrupt, before it crashes the board. Replaces the SDK's empty one
    void IRAM_ATTR esp_task_wdt_isr_user_handler() {
        // The interrupt saved where the task was that it interrupted, which most likely is what took too long. If
        // it was on the other core, this shows an idle one
        const TaskHandle_t task = xTaskGetCurrentTaskHandleForCPU(xPortGetCoreID());
        // First in FreeRTOS's task structure: the top of its stack, with its registers
        locate(task ? *reinterpret_cast<void* const*>(task) : nullptr);
        copy(crash.what, sizeof(crash.what), DRAM_STR("Task watchdog: a task took too long"));
        located = described = true;
    }
}

namespace CrashRecord {
    void take(const JsonObject entry) {
        if (alive.marker == Marker) {
            Vitals& before = alive.vitals;
            before.app[sizeof(before.app) - 1] = before.version[sizeof(before.version) - 1] = '\0';
            entry["ranSeconds"] = before.ranSeconds;
            if (before.time) entry["time"] = before.time;
            entry["heapFree"] = before.heapFree;
            entry["heapLowest"] = before.heapLowest;
            entry["heapLargest"] = before.heapLargest;
            entry["psramFree"] = before.psramFree;
            // Copied: ArduinoJson keeps the pointer of a const char*, but not of a char*
            entry["app"] = before.app;
            entry["version"] = before.version;
        }
        if (noted.marker == Marker) {
            noted.text[sizeof(noted.text) - 1] = '\0';
            entry["note"] = noted.text;
        }
        if (crash.marker == Marker) {
            crash.what[sizeof(crash.what) - 1] = crash.task[sizeof(crash.task) - 1] = crash.otherTask[sizeof(crash.otherTask) - 1] = '\0';
            const JsonObject out = entry["crash"].to<JsonObject>();
            out["what"] = crash.what;
            out["task"] = crash.task;
            out["otherTask"] = crash.otherTask;
            out["core"] = crash.core;
            const JsonArray backtrace = out["backtrace"].to<JsonArray>();
            for (uint32_t i = 0; i < crash.depth && i < MaxDepth; ++i) {
                char address[12];
                snprintf(address, sizeof(address), "0x%08x", static_cast<unsigned>(crash.backtrace[i]));
                backtrace.add(address);
            }
        }
        alive.marker = noted.marker = crash.marker = 0;
    }

    void update(const Vitals& vitals) {
        alive.marker = 0;
        alive.vitals = vitals;
        alive.marker = Marker;
    }

    void note(const char* text) {
        strlcpy(noted.text, text, sizeof(noted.text));
        noted.marker = Marker;
    }
}
