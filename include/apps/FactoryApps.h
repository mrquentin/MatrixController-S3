#pragma once

#ifndef _FACTORYAPPS_h
#define _FACTORYAPPS_h

#include <cstddef>
#include <cstdint>

/// The app packages that come with the firmware (apps/factory/), so that a new board has some and one updated
/// from firmware that had them built in keeps them, also without internet. AppManager installs each once,
/// like any other package: from then on they are updated and removed on their own.
struct FactoryApp {
    const char* id;
    const uint8_t* data;
    size_t size;
};

namespace FactoryApps {
    /// In the order they're listed in. The last entry's id is nullptr.
    extern const FactoryApp* const All;
}

#endif
