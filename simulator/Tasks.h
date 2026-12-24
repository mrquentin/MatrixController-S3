#pragma once
#include <cstdint>
#include <string_view>

/// Runs the jobs that are due at now. Call before each frame.
void runTasks(uint32_t now);

/// Makes the PeriodicTask with this name run on the next runTasks(), if enabled: its sample data changed.
void refreshTask(std::string_view name);
