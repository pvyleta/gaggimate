#pragma once

// Native-test stand-in for the STM32 task watchdog's heartbeat hook. The suite that includes it defines recordTaskAlive().

#include <cstdint>

namespace task_watchdog {
// TASK_THERMOCOUPLE: used by test_thermocouple_cutoff; TASK_COUNT: GmTaskMarks.h means "not watched" by it
enum Task : uint8_t { TASK_HEATER, TASK_THERMOCOUPLE, TASK_COUNT };
} // namespace task_watchdog

void recordTaskAlive(task_watchdog::Task task);
inline void gm_task_alive(task_watchdog::Task task) { recordTaskAlive(task); }
