// STM32 port: faults on purpose (gm_test_fault.h), built only by the faulttest envs. What each kind must leave in the
// post-mortem record: faults-and-watchdog.md 9.3.
#include "gm_test_fault.h"

#include <Arduino.h>
#include <GaggiuinoV3Outputs.h>
#include <atomic>
#include <esp_compat.h> // gm_log(); the build script force-includes it only into fork/stm32/app/ and the libraries
#include <gm_postmortem.h>
#include <gm_task_watchdog.h>
#include <stdlib.h>
#include <string.h>

#ifndef GM_STM32_TEST_FAULT_KIND
#define GM_STM32_TEST_FAULT_KIND 3
#endif
#ifndef GM_STM32_TEST_FAULT_DELAY_MS
#define GM_STM32_TEST_FAULT_DELAY_MS 20000
#endif
static_assert(GM_STM32_TEST_FAULT_KIND >= 1 && GM_STM32_TEST_FAULT_KIND <= 20,
              "GM_STM32_TEST_FAULT_KIND: 1 to 20 (faults-and-watchdog.md 9.3)");

// Which fault: GM_STM32_TEST_FAULT_KIND, unless something rewrote this before the fault time. The BlackPill sim's tests do,
// so that one test build covers every kind (fork/sim-stm32/tests/fault_traps.robot).
extern "C" {
__attribute__((used)) volatile uint32_t gm_test_fault_kind = GM_STM32_TEST_FAULT_KIND;
}

// Each call fills a 64-byte buffer from the top down, then calls again, so the stack is written downwards in order, as a real
// overflow writes it, until a write reaches the guard. The buffer is still used after the call, so the recursion cannot
// become a loop; the check on `caller` never ends it, and keeps the compiler from calling it endless.
extern "C" __attribute__((noinline, used)) void gm_test_fault_descend(volatile uint8_t *caller) {
    volatile uint8_t frame[64];
    if (caller == reinterpret_cast<volatile uint8_t *>(1))
        return;
    for (int i = static_cast<int>(sizeof(frame)) - 1; i >= 0; --i)
        frame[i] = caller != nullptr ? caller[i] : 0;
    gm_test_fault_descend(frame);
    frame[0] = frame[1];
}

// Thread mode leaves its task stack for the main stack (CONTROL.SPSEL = 0) and descends there, as an interrupt that nests too
// deep would. Naked, because compiled code would still address its locals on the task stack.
extern "C" __attribute__((naked, noinline)) void gm_test_fault_descend_main_stack() {
    __asm volatile("mrs r0, control\n\t"
                   "bic r0, r0, #2\n\t"
                   "msr control, r0\n\t"
                   "isb\n\t"
                   "movs r0, #0\n\t"
                   "bl gm_test_fault_descend\n\t"
                   "b .");
}

// The core's Error_Handler(), which hal_conf_extra.h sends to the fail-safe stop. A function of its own, so that the record's
// `pc`, the return address of that call, lies in a function the sim's tests can find
// (fork/sim-stm32/tests/failsafe_entries.robot).
extern "C" __attribute__((noinline, used)) void gm_test_fault_error_handler() { Error_Handler(); }

namespace {

// More than the F411's whole RAM (128 KB), so newlib's _sbrk_r cannot grow the heap by it and calls the malloc-failed hook
// (heap_useNewlib_ST.c), and below newlib's own limit on a request, above which malloc() returns null without asking.
constexpr size_t kTooMuchHeap = 192u * 1024u;

// An interrupt that nothing in this build handles, so its vector is gm_failsafe.cpp's gm_unused_vector. The record's IPSR is
// 16 + its number (81 on the F411).
constexpr IRQn_Type kUnusedIrq = FPU_IRQn;

// The first 16 bytes of a task's stack, which FreeRTOS's stack-overflow check method 2 compares with their fill value at every
// switch away from that task (STM32FreeRTOSConfig.h).
constexpr size_t kStackCheckBytes = 16;

// Overwrites the checked bytes of a task that is not running. A real overflow of the running task cannot reach them: the MPU
// guard of the running task's stack, 32 bytes at its bottom (gm_fault_traps.h), faults at the first write into it, and the
// exception's own frame into it is a MemManage fault too (kinds 5 and 7). The guard covers only the running task, though, so a
// stray write from another task, as this one, is what the hook still catches: at the target's next switch away.
// Returns false if no task has that name.
bool corruptStackCheck(const char *name) {
    char shortName[configMAX_TASK_NAME_LEN];
    strncpy(shortName, name, sizeof(shortName) - 1);
    shortName[sizeof(shortName) - 1] = '\0';
    const TaskHandle_t task = xTaskGetHandle(shortName);
    if (task == nullptr)
        return false;
    // eGetFreeStackSpace pdFALSE: no stack is measured. The state passed is not eInvalid, so the kernel does not look it up.
    TaskStatus_t status;
    vTaskGetInfo(task, &status, pdFALSE, eBlocked);
    gm_log('W', "test", "overwriting the stack check of task %s at 0x%08lx", shortName,
           static_cast<unsigned long>(reinterpret_cast<uintptr_t>(status.pxStackBase)));
    taskENTER_CRITICAL();
    memset(status.pxStackBase, 0, kStackCheckBytes);
    taskEXIT_CRITICAL();
    return true;
}

// A Thumb `bx lr` and a `nop` in RAM, where nothing may execute.
uint16_t ramCode[2] = {0x4770u, 0xbf00u};

// The level the firmware last wrote to an output's pin (its output data register), on or off.
bool outputOn(const GaggiuinoV3Output &out) {
    const bool high = (*portOutputRegister(digitalPinToPort(out.pin)) & digitalPinToBitMask(out.pin)) != 0;
    return high == (out.onLevel != 0);
}

// How long WatchedTaskStopper looks for a moment to suspend a task, and then for its output to be on. The zero-cross
// interrupt drives the pump's gate on only in the half-cycles it fires, and a check once per loop pass can keep landing in
// the same phase of that pattern, so the output is watched rather than read once. 250 ms is 25 zero-crosses at 50 Hz, so
// any power from 4 % fires the gate in it; it makes the loop's pass at most two such waits longer.
constexpr TickType_t kWatchTicks = pdMS_TO_TICKS(250);

// Whether an output is on, or comes on within kWatchTicks. Called with its task suspended, so only an interrupt changes it.
bool outputComesOn(const GaggiuinoV3Output &out) {
    for (const TickType_t start = xTaskGetTickCount(); !outputOn(out); vTaskDelay(1))
        if (xTaskGetTickCount() - start >= kWatchTicks)
            return false;
    return true;
}

// Stops the task that marks a watchdog slot, so that the supervisor sees that mark go stale while every other task runs on.
// The mark is a plain store that says nothing of who made it (gm_task_watchdog.h), so the task is found by the name its
// creator gave it, with xTaskGetHandle(). uxTaskGetSystemState() would list every task, but it also measures every stack,
// the running task's included, and reading that one's guard faults (gm_fault_traps.h).
//
// A name can belong to more than one task: the brew and the steam switch both run DigitalInput::loopTask. So the first
// task of that name is suspended, and if the slot's mark still moves after twice the slot's longest normal pass, it was the
// wrong one. It stays suspended while the next is tried, because xTaskGetHandle() searches the suspended tasks last and so
// finds one not tried yet; the wrong ones are resumed once the right one is found, or once none is left. Used by the loop
// task only, once per pass.
//
// A task is suspended only while it waits between passes (eBlocked), not part-way through one that time slicing interrupted,
// where it could hold a lock the loop task needs next. With `output`, it stays suspended only if that output is on, or comes
// on within kWatchTicks: read after the suspension, as the task could switch it off up to then. Otherwise it is resumed and
// tried again at the next loop pass. So a task that drives the output itself (the heater's) leaves it on while it is
// stopped, and one whose output an interrupt drives (the pump's) is seen to leave it running.
class WatchedTaskStopper {
  public:
    enum class State { TRYING, STOPPED, NOT_FOUND };

    State poll(task_watchdog::Task slot, const char *name, const GaggiuinoV3Output *output = nullptr) {
        if (_state != State::TRYING)
            return _state;
        if (_suspended != nullptr) {
            const uint32_t waited = xTaskGetTickCount() - _suspendedAt;
            if (waited <= 2u * task_watchdog::LONGEST_PASS_MS[slot])
                return _state;
            if (gm_task_marks[slot].load(std::memory_order_relaxed) == _markAtSuspend)
                return finish(State::STOPPED);  // the slot's mark stopped with this task: the supervisor's stop follows
            _wrong[_wrongCount++] = _suspended; // the slot marks on without it
            _suspended = nullptr;
        }
        // xTaskGetHandle() asserts on a name longer than the kernel keeps.
        char shortName[configMAX_TASK_NAME_LEN];
        strncpy(shortName, name, sizeof(shortName) - 1);
        shortName[sizeof(shortName) - 1] = '\0';
        const TaskHandle_t next = xTaskGetHandle(shortName);
        if (next == nullptr || tried(next) || _wrongCount == kMaxWrong)
            return finish(State::NOT_FOUND);
        const uint32_t suspendedMs = suspend(next, output);
        if (suspendedMs == 0)
            return _state; // no moment found in this pass: the next pass tries again
        // Read after the suspension, so a mark the candidate made just before it does not count as one made after.
        _markAtSuspend = gm_task_marks[slot].load(std::memory_order_relaxed);
        _suspendedAt = xTaskGetTickCount();
        _suspended = next;
        // The uptime of the suspension, which the sim's tests compare with the stop's in the post-mortem record
        // (fork/sim-stm32/tests/task_stalls.robot).
        gm_log('W', "test", "suspended task %s at %lu ms to stall slot %s", shortName, static_cast<unsigned long>(suspendedMs),
               task_watchdog::LABELS[slot]);
        return _state;
    }

  private:
    static constexpr uint8_t kMaxWrong = 4;

    // Suspends `task` as the class comment says, trying for up to kWatchTicks. Returns the uptime (millis(), the clock of
    // the post-mortem record's uptime) at which it was suspended, or 0 with the task running.
    static uint32_t suspend(TaskHandle_t task, const GaggiuinoV3Output *output) {
        for (const TickType_t start = xTaskGetTickCount(); xTaskGetTickCount() - start < kWatchTicks; vTaskDelay(1)) {
            if (eTaskGetState(task) != eBlocked)
                continue; // part-way through a pass
            vTaskSuspend(task);
            const uint32_t at = millis();
            if (output == nullptr || outputComesOn(*output))
                return at;
            vTaskResume(task);
            return 0;
        }
        return 0;
    }

    bool tried(TaskHandle_t task) const {
        for (uint8_t i = 0; i < _wrongCount; ++i)
            if (_wrong[i] == task)
                return true;
        return false;
    }

    State finish(State state) {
        for (uint8_t i = 0; i < _wrongCount; ++i)
            vTaskResume(_wrong[i]);
        _wrongCount = 0;
        _state = state;
        return _state;
    }

    State _state = State::TRYING;
    TaskHandle_t _suspended = nullptr;
    TaskHandle_t _wrong[kMaxWrong] = {};
    uint8_t _wrongCount = 0;
    uint32_t _markAtSuspend = 0;
    TickType_t _suspendedAt = 0;
};

WatchedTaskStopper brewSwitchStopper;
WatchedTaskStopper heaterStopper;
WatchedTaskStopper pumpStopper;
WatchedTaskStopper thermocoupleStopper;
WatchedTaskStopper adcStopper;

} // namespace

void gm_test_fault_poll() {
    static bool announced = false;
    if (!announced) {
        announced = true;
#ifdef GM_STM32_TEST_FAULT_EVERY_BOOT
        gm_log('W', "test", "test-fault build: fault %d in %u ms at every boot", GM_STM32_TEST_FAULT_KIND,
               static_cast<unsigned>(GM_STM32_TEST_FAULT_DELAY_MS));
#else
        gm_log('W', "test", "test-fault build: fault %d in %u ms unless this boot found a record", GM_STM32_TEST_FAULT_KIND,
               static_cast<unsigned>(GM_STM32_TEST_FAULT_DELAY_MS));
#endif
    }
#ifdef GM_STM32_TEST_FAULT_EVERY_BOOT
    // Fault at every boot, record or not, so a slot on trial fails 3 times and is rejected (firmware-update.md 5.3).
    if (millis() < GM_STM32_TEST_FAULT_DELAY_MS)
        return;
#else
    if (gm_postmortem_found_record() || millis() < GM_STM32_TEST_FAULT_DELAY_MS)
        return;
#endif
    // Values go through volatiles, so that the compiler emits the access or the division itself, not a trap of its own for a
    // null address or a zero divisor it can see.
    switch (gm_test_fault_kind) {
    case 1: {
        // A read from 0x60000000, the external-memory region, where the F411 has nothing (no FMC): a precise bus error.
        const uint32_t value = *reinterpret_cast<volatile uint32_t *>(0x60000000u);
        __asm volatile("" : : "r"(value));
        break;
    }
    case 2:
        // The loop task blocks for good and stops marking itself alive. Expected within about 2 s: stop=task-stall task=loop.
        for (;;)
            vTaskDelay(portMAX_DELAY);
    case 3: {
        // A read through a null pointer: the null guard.
        static volatile uintptr_t nullAddress = 0;
        // cppcheck-suppress nullPointer ; the fault this kind is for
        const uint32_t value = *reinterpret_cast<volatile uint32_t *>(nullAddress);
        __asm volatile("" : : "r"(value));
        break;
    }
    case 4: {
        // A 32-bit integer division by zero: SDIV.
        static volatile int32_t divisor = 0;
        // cppcheck-suppress zerodiv ; the fault this kind is for
        const int32_t quotient = 1000 / divisor;
        __asm volatile("" : : "r"(quotient));
        break;
    }
    case 5:
        // The loop task's stack overflows into its guard.
        gm_test_fault_descend(nullptr);
        break;
    case 6:
        // A call into RAM: execute-never refuses the first instruction fetch.
        reinterpret_cast<void (*)()>(reinterpret_cast<uintptr_t>(ramCode) | 1u)();
        break;
    case 7:
        // The main stack overflows into its guard. The kernel's interrupts stay masked, so that no task switch sees the loop
        // task on the main stack; the faults' priority is above that mask.
        taskENTER_CRITICAL();
        gm_test_fault_descend_main_stack();
        break;
    case 9:
        // The brew switch's task is suspended, so it stops marking itself alive while the loop and the control tasks run on
        // (T-83). Expected within about 2 s: stop=task-stall task=brew.
        if (brewSwitchStopper.poll(task_watchdog::TASK_BREW_SWITCH, "DigitalInput::loop") != WatchedTaskStopper::State::NOT_FOUND)
            return;
        break; // no task of that name stops the slot's mark: the trap below says so
    case 10:
        // The heater's task is suspended at a moment the heater is on. That task alone switches the heater, so it stays on
        // while every other task runs on. Expected within the heater's 2 s timeout plus one check (100 ms) of the suspension:
        // stop=task-stall task=heater, with the heater off at the stop.
        if (heaterStopper.poll(task_watchdog::TASK_HEATER, "Heater::loop", &GAGGIUINO_V3_HEATER) !=
            WatchedTaskStopper::State::NOT_FOUND)
            return;
        break;
    case 11:
        // The pump's task is suspended at a moment the pump's gate is on. The zero-cross interrupt drives the gate at the level
        // the task last set, so the pump runs on. Expected within the pump's 1 s timeout plus one check: stop=task-stall
        // task=pump.
        if (pumpStopper.poll(task_watchdog::TASK_PUMP, "DimmedPump::loop", &GAGGIUINO_V3_PUMP) !=
            WatchedTaskStopper::State::NOT_FOUND)
            return;
        break;
    case 12: {
        // A kernel call with a null queue handle fails the kernel's own configASSERT. The kernel's C files are built with the
        // fork's configASSERT (STM32FreeRTOSConfig.h): stop=assert, `pc` in uxQueueMessagesWaiting().
        static QueueHandle_t volatile noQueue = nullptr;
        const UBaseType_t waiting = uxQueueMessagesWaiting(noQueue);
        __asm volatile("" : : "r"(waiting));
        break;
    }
    case 13:
        // newlib's abort() ends in _exit(), as assert(), std::terminate and a pure virtual call do: stop=exit, `pc` in _exit().
        abort();
    case 14: {
        // More heap than there is: the malloc-failed hook (stop=malloc, code 2). The block goes through a volatile, because
        // GCC drops a malloc() whose block is only freed, and with it the call; freed only if the hook did not stop.
        static volatile size_t size = kTooMuchHeap;
        static void *volatile block = nullptr;
        block = malloc(size);
        free(block);
        break;
    }
    case 15:
        // An enabled interrupt that nothing handles, made pending by software: stop=unused-vector, IPSR = 16 + its number.
        NVIC_EnableIRQ(kUnusedIrq);
        NVIC_SetPendingIRQ(kUnusedIrq);
        __DSB();
        __ISB();
        break;
    case 16:
        // The core's Error_Handler(): stop=error-handler code=9, `pc` in gm_test_fault_error_handler().
        gm_test_fault_error_handler();
        break;
    case 17:
        // The non-maskable interrupt, made pending by software: stop=nmi code=8, IPSR 2.
        SCB->ICSR = SCB_ICSR_NMIPENDSET_Msk;
        __DSB();
        __ISB();
        break;
    case 18:
        // The heater's task finds its stack check overwritten at its next switch away, within its 10 ms pass:
        // stop=stack-overflow code=3, the record names the task. The loop task waits here for it.
        if (!corruptStackCheck("Heater::loop"))
            break; // no task of that name: the trap below says so
        vTaskDelay(pdMS_TO_TICKS(100));
        break;
    case 19:
        // The thermocouple's task is suspended. The heater's task runs on with the last reading, so the heater heats on with
        // nothing watching the boiler. Expected within the thermocouple's 1 s timeout plus one check of the suspension:
        // stop=task-stall task=tc.
        if (thermocoupleStopper.poll(task_watchdog::TASK_THERMOCOUPLE, "Max31855Thermocouple::monitor") !=
            WatchedTaskStopper::State::NOT_FOUND)
            return;
        break;
    case 20:
        // The ADC's task is suspended, so the pressure samples stop. In POWER mode the pump runs on; with a pressure target
        // the stale guard holds it off (gm_pressure_guard.h). Expected within the ADC's 2 s timeout plus one check:
        // stop=task-stall task=adc.
        if (adcStopper.poll(task_watchdog::TASK_ADC, "ADSAdc::loop") != WatchedTaskStopper::State::NOT_FOUND)
            return;
        break;
    default: {
        // A 64-bit integer division by zero: the run-time library hands it to __aeabi_ldiv0 (gm_fault_traps.cpp), which
        // divides by zero in hardware.
        static volatile uint64_t divisor = 0;
        // cppcheck-suppress zerodiv ; the fault this kind is for
        const uint64_t quotient = 1000u / divisor;
        __asm volatile("" : : "r"(static_cast<uint32_t>(quotient)));
        break;
    }
    }
    // Only if the fault did not happen: an undefined instruction, a UsageFault (cfsr=0x00010000) with pc here.
    __builtin_trap();
}
