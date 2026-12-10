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

#ifdef GM_STM32_DIAG
// The longest gap, in ticks, between two marks of each task since the diagnostics task last took it (it reads and resets the
// slot). This is the quantity the supervisor compares with the task's timeout. Written only by the marking task. Defined in
// gm_diag.cpp.
extern std::atomic<uint32_t> gm_diag_gap_max[task_watchdog::TASK_COUNT];
#endif

#ifdef GM_STM32_TEST_FAULT
// Test-fault builds only (faults-and-watchdog.md 9.3): the task that last marked each slot, so gm_test_fault_poll() can
// stop a task other than the loop and the supervisor sees that task's mark go stale (T-83). Defined in
// gm_postmortem.cpp.
extern std::atomic<TaskHandle_t> gm_test_fault_marking_task[task_watchdog::TASK_COUNT];
#endif

// Mark the calling task alive: one read of the tick counter (a plain load on this port) and one 32-bit store. No lock, no
// critical section, nothing that can block or delay the caller. With GM_STM32_DIAG it also reads the slot's previous mark and
// keeps the longest gap: one more load, a subtraction and a compare. A test-fault build also stores the caller's handle.
inline void gm_task_alive(task_watchdog::Task task) {
    const uint32_t now = xTaskGetTickCount();
#ifdef GM_STM32_DIAG
    const uint32_t previous = gm_task_marks[task].load(std::memory_order_relaxed);
    if (previous != task_watchdog::NEVER) {
        const int32_t gap = static_cast<int32_t>(now - previous); // marks are `tick | 1`, so up to one tick short
        if (gap > static_cast<int32_t>(gm_diag_gap_max[task].load(std::memory_order_relaxed)))
            gm_diag_gap_max[task].store(static_cast<uint32_t>(gap), std::memory_order_relaxed);
    }
#endif
#ifdef GM_STM32_TEST_FAULT
    gm_test_fault_marking_task[task].store(xTaskGetCurrentTaskHandle(), std::memory_order_relaxed);
#endif
    gm_task_marks[task].store(task_watchdog::mark(now), std::memory_order_relaxed);
}

// Create the supervisor task. Call once from setup(), before vTaskStartScheduler(); the supervisor starts the hardware
// watchdog when the scheduler runs it.
void gm_task_watchdog_start();
