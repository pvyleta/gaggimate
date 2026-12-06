#pragma once
// STM32 port: the task watchdog. Each control task calls gm_task_alive() once per pass; a supervisor task at the highest
// priority (src/controller/stm32_task_watchdog.cpp) checks the marks every 100 ms and reloads the hardware watchdog
// (IWatchdog) only while all of them are fresh. When one is stale it calls gm_failsafe_stop(GM_FAULT_TASK_STALL), which
// drives the outputs off at once and stops feeding the watchdog, so the chip resets within the watchdog's timeout. The
// rules and timeouts are in gm_task_watchdog_logic.h.
//
// For C++ translation units of env:controller-stm32-blackpill only; callers guard it with GM_PLATFORM_STM32.
#include <STM32FreeRTOS.h>
#include <atomic>
#include <stdint.h>

#include "gm_task_watchdog_logic.h"

// One slot per task in task_watchdog::Task, written only by that task. Defined in stm32_task_watchdog.cpp.
extern std::atomic<uint32_t> gm_task_marks[task_watchdog::TASK_COUNT];

// Mark the calling task alive: one read of the tick counter (a plain load on this port) and one 32-bit store. No lock, no
// critical section, nothing that can block or delay the caller.
inline void gm_task_alive(task_watchdog::Task task) {
    gm_task_marks[task].store(task_watchdog::mark(xTaskGetTickCount()), std::memory_order_relaxed);
}

// Create the supervisor task. Call once from setup(), before vTaskStartScheduler(); the supervisor starts the hardware
// watchdog when the scheduler runs it.
void gm_task_watchdog_start();
