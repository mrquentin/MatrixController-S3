#include "net/TlsMemory.h"

#include <Arduino.h>
#include <mbedtls/platform.h>

namespace {
    /// Smaller ones stay in the internal memory, which is faster: the handshake calculates with them
    constexpr size_t LargeBlock = 1024;
    constexpr uint32_t Psram = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    constexpr uint32_t Internal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;

    void* allocate(const size_t count, const size_t size) {
        // heap_caps_calloc() checks that the two don't overflow
        const bool large = size > 0 && count >= (LargeBlock + size - 1) / size;
        void* block = heap_caps_calloc(count, size, large ? Psram : Internal);
        return block ? block : heap_caps_calloc(count, size, large ? Internal : Psram);
    }
}

void TlsMemory::usePsram() {
    mbedtls_platform_set_calloc_free(allocate, heap_caps_free);
}
