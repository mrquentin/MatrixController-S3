#pragma once

#ifndef _MATRIX_MATRIXAPP_h
#define _MATRIX_MATRIXAPP_h

#include "apps/App.h"

/// The version of what the controller offers to apps. A controller runs apps made for its major version
/// and up to its minor version. Raise the minor when something is added, the major when something that
/// apps use changes or goes away.
constexpr int MatrixApiMajor = 1;
constexpr int MatrixApiMinor = 0;

/// The app in this package, defined by MATRIX_APP.
App& matrixApp();

/// Put this in one source file of the app: MATRIX_APP(ClockApp)
#define MATRIX_APP(Class)      \
    App& matrixApp() {         \
        static Class instance; \
        return instance;       \
    }

#endif
