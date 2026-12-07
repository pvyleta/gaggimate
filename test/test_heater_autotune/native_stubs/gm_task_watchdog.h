#pragma once

#include <cstdint>

namespace task_watchdog {
enum Task : uint8_t { TASK_HEATER };
}

void recordTaskAlive(task_watchdog::Task task);
inline void gm_task_alive(task_watchdog::Task task) { recordTaskAlive(task); }
