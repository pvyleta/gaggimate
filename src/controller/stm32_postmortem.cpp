// STM32 port, T-15: why the controller last stopped, kept across the reset, and why the chip last reset, reported over USB CDC.
// Not run on hardware. What the report lines mean and how T-12 uses them: STM32-PORT.md section 11. Rules and format:
// gm_postmortem_logic.h.
//
// Where the record lives: the RTC backup registers BKP0R to BKP16R. They are in the backup domain, which a system reset (the
// independent watchdog, a software reset, the NRST pin, a brown-out) does not touch; only a backup-domain reset clears them
// (both VDD and VBAT gone, or the BDRST bit). Nothing else in this build uses them (the core writes one only for the HID
// bootloader, which this build does not use). A RAM .noinit section would also survive a watchdog reset, but the variant's
// linker script has none and the heap starts right after .bss. Writing them needs the PWR clock and the DBP bit, nothing else on
// the F4 (the core's enableBackupDomain() does the same two; the RTC clock is not needed).
#ifdef GM_PLATFORM_STM32

#include <Arduino.h>
#include <gm_postmortem.h>
#include <gm_remote_log.h>
#include <gm_usb_log.h>
#include <stddef.h>

namespace pm = gm_postmortem;

static_assert(pm::RESET_BOR == RCC_CSR_BORRSTF && pm::RESET_PIN == RCC_CSR_PINRSTF && pm::RESET_POR == RCC_CSR_PORRSTF &&
                  pm::RESET_SOFTWARE == RCC_CSR_SFTRSTF && pm::RESET_IWDG == RCC_CSR_IWDGRSTF &&
                  pm::RESET_WWDG == RCC_CSR_WWDGRSTF && pm::RESET_LOW_POWER == RCC_CSR_LPWRRSTF,
              "the RCC_CSR reset flags are not where gm_postmortem_logic.h expects them");
static_assert(offsetof(RTC_TypeDef, BKP19R) - offsetof(RTC_TypeDef, BKP0R) == 19u * 4u, "backup registers not consecutive");
static_assert(pm::WORDS <= 20, "the record needs more than the F411's 20 backup registers");
#ifdef GM_STM32_SLOTS
// SQ-02 (STM32-PORT.md 13.8): BKP17R to BKP19R belong to the bootloader.
static_assert(pm::WORDS <= 17, "the record runs into BKP17R, the bootloader's mode word");
#endif

namespace {

volatile uint32_t *backup() { return &RTC->BKP0R; }

void unlockBackup() {
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    (void)RCC->APB1ENR; // the clock takes effect two cycles after the write
    PWR->CR |= PWR_CR_DBP;
    (void)PWR->CR;
}
void lockBackup() { PWR->CR &= ~PWR_CR_DBP; }

// Taken at boot, read by the reporting task only.
uint32_t resetFlags = 0;
uint32_t snapshot[pm::WORDS];
bool haveRecord = false;

// ---- Reporting -------------------------------------------------------------------------------------------------------------
constexpr uint32_t kPollMs = 100;
constexpr uint32_t kReporterStackBytes = 1024; // no printf; the diagnostics' stk record shows what it uses
char lineBuffer[pm::MAX_TEXT + 3];             // text, CR LF and the NUL of Line; used by the reporting task only

void markSeen() {
    taskENTER_CRITICAL(); // a few register writes; a stop cannot come in between and be overwritten
    unlockBackup();
    pm::markSeen(backup());
    lockBackup();
    taskEXIT_CRITICAL();
}

// Priority 0, not checked by the task watchdog. Polls the port every 100 ms; each time a terminal opens it, sends the report a
// line at a time, each only if the whole line fits the transmit queue (gm_usb_try_write); a line that does not fit is tried
// again at the next poll. SQ-03: with GM_REMOTE_LOG it also puts the whole report into the module's ring each time the module
// subscribes (the ring takes every line at once). The first time the stop line is queued to either, the record is marked seen.
void reporterTask(void *) {
    const uint32_t *record = haveRecord ? snapshot : nullptr;
    const uint8_t lines = pm::lineCount(record);
    pm::Pacer pacer;
#ifdef GM_REMOTE_LOG
    pm::Pacer remotePacer; // SQ-03: the same report to the module, each time it subscribes
#endif
    bool seen = false;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(kPollMs));
#ifdef GM_REMOTE_LOG
        while (remotePacer.poll(gm_remote_log_subscribed(), lines)) {
            pm::Line line(lineBuffer, pm::MAX_TEXT + 1);
            pm::formatLine(line, remotePacer.next(), millis(), resetFlags, record);
            size_t length = line.size();
            lineBuffer[length++] = '\r';
            lineBuffer[length++] = '\n';
            gm_remote_log_append(lineBuffer, length); // the ring never refuses a line
            if (record != nullptr && remotePacer.next() == 1 && !seen) {
                markSeen();
                seen = true;
            }
            remotePacer.written();
        }
#endif
        while (pacer.poll(Serial.dtr(), lines)) {
            pm::Line line(lineBuffer, pm::MAX_TEXT + 1);
            pm::formatLine(line, pacer.next(), millis(), resetFlags, record);
            size_t length = line.size();
            lineBuffer[length++] = '\r';
            lineBuffer[length++] = '\n';
            if (gm_usb_try_write(reinterpret_cast<const uint8_t *>(lineBuffer), length) != gm_usb_log::Verdict::Fits)
                break; // no room: again at the next poll; the port closed: poll() starts over when a terminal opens it
            if (record != nullptr && pacer.next() == 1 && !seen) {
                markSeen();
                seen = true;
            }
            pacer.written();
        }
    }
}

} // namespace

void gm_postmortem_record(const pm::Stop &stop) {
    unlockBackup(); // left unlocked: nothing runs after the stop but its spin
    pm::record(backup(), stop);
}

void gm_postmortem_boot() {
    resetFlags = RCC->CSR & pm::RESET_FLAGS;
    RCC->CSR |= RCC_CSR_RMVF; // cleared, so the next boot sees only its own cause
    unlockBackup();
#ifdef GM_STM32_SLOTS
    // SQ-02 (13.8): the bootloader read RCC_CSR and cleared it, and left what it read in BKP18R with the complement in BKP19R.
    // Taken once and zeroed. Without a matching pair (the bootloader is not there), RCC_CSR as read above.
    const uint32_t handed = RTC->BKP18R;
    if (RTC->BKP19R == ~handed) {
        resetFlags = handed & pm::RESET_FLAGS;
        RTC->BKP18R = 0;
        RTC->BKP19R = 0;
    }
#endif
    haveRecord = pm::onBoot(backup());
    if (haveRecord) {
        for (uint8_t i = 0; i < pm::WORDS; ++i)
            snapshot[i] = backup()[i];
    }
    lockBackup();
}

void gm_postmortem_start() { xTaskCreate(reporterTask, "postmortem", kReporterStackBytes, nullptr, tskIDLE_PRIORITY, nullptr); }

// ---- Faults on purpose, for T-12 ---------------------------------------------------------------------------------------------
#ifdef GM_STM32_TEST_FAULT
#include <gm_task_watchdog.h> // kind 9 stops a watched task by the handle its marks left
#ifndef GM_STM32_TEST_FAULT_DELAY_MS
#define GM_STM32_TEST_FAULT_DELAY_MS 20000
#endif
static_assert(GM_STM32_TEST_FAULT >= 1 && GM_STM32_TEST_FAULT <= 9, "GM_STM32_TEST_FAULT is 1 to 9 (STM32-PORT.md section 11)");

// Which fault: GM_STM32_TEST_FAULT, unless something rewrote this before the fault time. The BlackPill sim's tests do, so that
// one test build covers every kind (sim-stm32/tests/fault_traps.robot).
extern "C" __attribute__((used)) volatile uint32_t gm_test_fault_kind = GM_STM32_TEST_FAULT;

std::atomic<TaskHandle_t> gm_test_fault_marking_task[task_watchdog::TASK_COUNT] = {}; // gm_task_alive() fills it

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

// A Thumb `bx lr` and a `nop` in RAM, where nothing may execute.
static uint16_t ramCode[2] = {0x4770u, 0xbf00u};

void gm_test_fault_poll() {
    static bool announced = false;
    if (!announced) {
        announced = true;
#ifdef GM_STM32_TEST_FAULT_EVERY_BOOT
        gm_log('W', "test", "test-fault build: fault %d in %u ms at every boot", GM_STM32_TEST_FAULT,
               static_cast<unsigned>(GM_STM32_TEST_FAULT_DELAY_MS));
#else
        gm_log('W', "test", "test-fault build: fault %d in %u ms unless this boot found a record", GM_STM32_TEST_FAULT,
               static_cast<unsigned>(GM_STM32_TEST_FAULT_DELAY_MS));
#endif
    }
#ifdef GM_STM32_TEST_FAULT_EVERY_BOOT
    // T-32 (SQ-02 stage 3): fault at every boot, record or not, so a slot on trial fails three times and is rejected.
    if (millis() < GM_STM32_TEST_FAULT_DELAY_MS)
        return;
#else
    if (haveRecord || millis() < GM_STM32_TEST_FAULT_DELAY_MS)
        return;
#endif
    // What each must leave in the record: STM32-PORT.md section 11. Values go through volatiles, so that the compiler emits
    // the access or the division itself, not a trap of its own for a null address or a zero divisor it can see.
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
        const uint32_t value = *reinterpret_cast<volatile uint32_t *>(nullAddress);
        __asm volatile("" : : "r"(value));
        break;
    }
    case 4: {
        // A 32-bit integer division by zero: SDIV.
        static volatile int32_t divisor = 0;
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
    case 9: {
        // The brew switch's task is suspended, so it stops marking itself alive while the loop and the control tasks run on
        // (T-83). Expected within about 2 s: stop=task-stall task=brew. Suspending it again at a later pass changes nothing.
        const TaskHandle_t brewSwitch =
            gm_test_fault_marking_task[task_watchdog::TASK_BREW_SWITCH].load(std::memory_order_relaxed);
        if (brewSwitch == nullptr)
            break; // it never marked: the trap below says so
        vTaskSuspend(brewSwitch);
        return;
    }
    default: {
        // A 64-bit integer division by zero: the run-time library hands it to __aeabi_ldiv0 (stm32_fault_traps.cpp), which
        // divides by zero in hardware.
        static volatile uint64_t divisor = 0;
        const uint64_t quotient = 1000u / divisor;
        __asm volatile("" : : "r"(static_cast<uint32_t>(quotient)));
        break;
    }
    }
    // Only if the fault did not happen: an undefined instruction, a UsageFault (cfsr=0x00010000) with pc here.
    __builtin_trap();
}
#endif // GM_STM32_TEST_FAULT

#endif // GM_PLATFORM_STM32
