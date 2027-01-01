#pragma once

#ifndef _TLSMEMORY_h
#define _TLSMEMORY_h

namespace TlsMemory {
    /// Makes https connections keep their large buffers in PSRAM. Each needs about 40 KB, which the SDK takes
    /// from the internal memory only: next to the panel and WiFi there often isn't that much left, and then
    /// every https request fails. Call before the first connection.
    void usePsram();
}

#endif
