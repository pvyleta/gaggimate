// STM32 port: the supervisor of the task watchdog (gm_task_watchdog.h). Untested on hardware.
//
// Before this, the loop task reloaded IWatchdog after every pass, which proved only that the loop ran: a dead heater,
// thermocouple, ADC or pump task went unnoticed while the loop kept feeding the watchdog. Now only this supervisor reloads
// it, and only while every checked task has marked itself alive recently (rules and timeouts in gm_task_watchdog_logic.h).
//
// The supervisor runs at the highest priority, so a task that spins or hogs the processor cannot keep it from running, and
// it only loads the marks: it takes no lock and enters no critical section, so it cannot hold up a control task. Every
// CHECK_PERIOD_MS it copies the slots and asks task_watchdog::Checker, then
// - reloads IWatchdog if no task is stalled;
// - otherwise records the task in gm_stalled_task and calls gm_failsafe_stop(GM_FAULT_TASK_STALL): outputs off at once,
//   interrupts masked, no more reloads, so IWatchdog resets the chip within its timeout and it boots with the outputs off.
// If the supervisor itself stops (a scheduler that no longer switches, an interrupt storm, interrupts left masked), nothing
// reloads IWatchdog and the chip resets; the outputs stay at their last level until then.
#ifdef GM_PLATFORM_STM32

#include <Arduino.h>
#include <IWatchdog.h>
#include <gm_failsafe.h>
#include <gm_task_watchdog.h>

static_assert(configTICK_RATE_HZ == 1000, "gm_task_watchdog_logic.h counts in milliseconds");
static_assert(std::atomic<uint32_t>::is_always_lock_free, "a mark must be a plain store");

std::atomic<uint32_t> gm_task_marks[task_watchdog::TASK_COUNT] = {}; // all NEVER

// For a debugger, after a GM_FAULT_TASK_STALL stop: the task_watchdog::Task that was stale, or TASK_COUNT if the supervisor
// could not be created. Zeroed again by the reset.
extern "C" {
volatile uint8_t gm_stalled_task = 0;
}

namespace {

// 2 s nominal is 1.4 to 3.8 s over the LSI clock's 17 to 47 kHz, against a reload every 100 ms. It only has to catch a
// supervisor that stops and to end a stop; the tasks are timed by the supervisor on the crystal-driven tick.
constexpr uint32_t kHardwareTimeoutUs = 2000000;

void supervisorTask(void *) {
    TickType_t lastWake = xTaskGetTickCount();
    task_watchdog::Checker checker(lastWake);
    for (;;) {
        uint32_t marks[task_watchdog::TASK_COUNT];
        for (uint8_t task = 0; task < task_watchdog::TASK_COUNT; ++task)
            marks[task] = gm_task_marks[task].load(std::memory_order_relaxed);
        const uint8_t stalled = checker.check(xTaskGetTickCount(), marks);
        if (stalled != task_watchdog::TASK_COUNT) {
            gm_stalled_task = stalled;
            gm_failsafe_stop(GM_FAULT_TASK_STALL);
        }
        IWatchdog.reload();
        xTaskDelayUntil(&lastWake, pdMS_TO_TICKS(task_watchdog::CHECK_PERIOD_MS));
    }
}

} // namespace

void gm_task_watchdog_start() {
    // Started here, before the scheduler, so a scheduler that never runs the supervisor still ends in a reset.
    IWatchdog.begin(kHardwareTimeoutUs);
    // The highest priority: above the esp_timer service (configMAX_PRIORITIES - 2) and the kernel's timer task. 768 bytes:
    // the task calls nothing deeper than the checker and IWatchdog.reload().
    if (xTaskCreate(supervisorTask, "taskwdt", 768, nullptr, configMAX_PRIORITIES - 1, nullptr) != pdPASS) {
        gm_stalled_task = task_watchdog::TASK_COUNT;
        gm_failsafe_stop(GM_FAULT_TASK_STALL); // no supervisor means no reloads: stop now rather than run unwatched
    }
}

#endif // GM_PLATFORM_STM32
