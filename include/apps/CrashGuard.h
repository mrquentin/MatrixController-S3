#pragma once

#ifndef _CRASHGUARD_h
#define _CRASHGUARD_h

#include <string>

/// Marks the time that an installed app runs, so that the next start knows which one crashed or hung the
/// board. Installed apps can't normally do either: this is for mistakes in the firmware that only one app
/// runs into, which would otherwise restart the board forever.
///
/// While one exists, the task watchdog also restarts the board if the app never returns.
class CrashGuard {
public:
    explicit CrashGuard(const char* id);
    ~CrashGuard();
    CrashGuard(const CrashGuard&) = delete;
    CrashGuard& operator=(const CrashGuard&) = delete;

    /// The app that was running when the board last crashed, empty if it didn't or no app was. Only the first
    /// call tells.
    static std::string takeCrashed();

private:
    bool _watched;
};

#endif
