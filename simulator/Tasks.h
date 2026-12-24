#pragma once
#include <string_view>

/// Runs the tasks whose wait is over at millis(), each up to its next wait. Call before each frame.
void runTasks();

/// Makes the PeriodicTask with this name run on the next runTasks(), or after the run it is in, if enabled: its sample data changed.
void refreshTask(std::string_view name);
