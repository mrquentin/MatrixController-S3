#pragma once
#include <cstdint>
#include <cstdlib>
#include <string>

uint32_t millis();
void delay(uint32_t ms);

// Kept over a software restart: ui/simulator/board.svelte.ts copies this section into the restarted board
#define RTC_NOINIT_ATTR __attribute__((section("rtc_noinit"), used))

struct String : std::string {
    using std::string::string;
    using std::string::operator=;
    explicit String(int value) : std::string(std::to_string(value)) {}
    size_t write(uint8_t byte) { push_back(byte); return 1; }
    size_t write(const uint8_t* data, size_t length) {
        append(reinterpret_cast<const char*>(data), length);
        return length;
    }
};

inline struct {
    void begin(int) {}
} Serial;

struct SimulatedChip {
    void restart();

    // Only declared, for SystemManager::describe(). It's never used here, so linking fails if that changes
    uint32_t getFreeHeap() const;
    uint32_t getMaxAllocHeap() const;
    uint32_t getMinFreeHeap() const;
    uint32_t getPsramSize() const;
    uint32_t getFreePsram() const;
    uint32_t getCpuFreqMHz() const;
    const char* getChipModel() const;
};
inline SimulatedChip ESP;

constexpr uint32_t MALLOC_CAP_SPIRAM = 0, MALLOC_CAP_8BIT = 0;
inline void* heap_caps_malloc(size_t bytes, uint32_t) { return malloc(bytes); }
inline void* heap_caps_realloc(void* memory, size_t bytes, uint32_t) { return realloc(memory, bytes); }
inline size_t heap_caps_get_free_size(uint32_t) { return 2 * 1024 * 1024; }

enum esp_reset_reason_t {
    ESP_RST_POWERON, ESP_RST_EXT, ESP_RST_SW, ESP_RST_PANIC, ESP_RST_INT_WDT, ESP_RST_TASK_WDT,
    ESP_RST_WDT, ESP_RST_DEEPSLEEP, ESP_RST_BROWNOUT, ESP_RST_SDIO
};
esp_reset_reason_t esp_reset_reason();
int64_t esp_timer_get_time();
