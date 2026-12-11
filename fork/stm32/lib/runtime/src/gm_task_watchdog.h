#pragma once
// STM32 port: the task watchdog. Each control task calls gm_task_alive() as it runs, normally once per pass and from inside
// long-running control loops; a supervisor task at the highest priority (gm_task_watchdog.cpp) checks the
// marks every 100 ms and reloads the hardware watchdog (IWatchdog) only while all of them are fresh. When one is stale the
// supervisor calls gm_failsafe_stop(GM_FAULT_TASK_STALL), which drives the outputs off at once and stops feeding the watchdog,
// so the chip resets within the watchdog's timeout. The rules and timeouts are in gm_task_watchdog_logic.h.
//
// For C++ translation units of env:controller-stm32-blackpill only; callers guard it with GM_PLATFORM_STM32.
#include <STM32FreeRTOS.h>
#include <atomic>
#include <stdint.h>

#include "gm_task_watchdog_logic.h"

// One slot per task in task_watchdog::Task, written only by that task. Defined in gm_task_watchdog.cpp.
extern std::atomic<uint32_t> gm_task_marks[task_watchdog::TASK_COUNT];

// For a debugger, after a GM_FAULT_TASK_STALL stop: the task_watchdog::Task that was stale, or TASK_COUNT if the supervisor
// could not be created. Zeroed again by the reset. Defined in gm_task_watchdog.cpp.
extern "C" volatile uint8_t gm_stalled_task;

// Mark the calling task alive: one read of the tick counter (a plain load on this port) and one 32-bit store, and nothing else.
// No lock, no critical section, nothing that can block or delay the caller. The diagnostics read the marks from their own
// task (gm_diag.cpp), and a test-fault build finds a task to stop by its name (gm_test_fault.cpp).
inline void gm_task_alive(task_watchdog::Task task) {
    gm_task_marks[task].store(task_watchdog::mark(xTaskGetTickCount()), std::memory_order_relaxed);
}

// Start the hardware watchdog (IWatchdog), then create the supervisor task, which reloads it. Call once from setup(),
// before vTaskStartScheduler(), so a scheduler that never runs the supervisor still ends in a reset.
void gm_task_watchdog_start();
