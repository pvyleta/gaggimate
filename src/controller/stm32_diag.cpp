// STM32 port, T-06: bring-up diagnostics. Built only with -DGM_STM32_DIAG (env:controller-stm32-blackpill sets it for now).
// Not run on hardware. What each logged field means and which values are a problem: STM32-PORT.md section 10.
//
// One task of its own, "diag", at priority 0 (tskIDLE_PRIORITY): below every control task (all priority 1 or higher), so it
// runs only when none of them is ready, and it is not in the task watchdog's list (gm_task_watchdog_logic.h). Every
// GM_DIAG_PERIOD_MS it reads the numbers below and writes a few short lines to USB CDC, in the same format as the other log
// lines: [ms][I][diag] <record> key=value ...
//
// It must never block or slow a control task, and USB CDC writes can spin when no host is reading (USBSerial::write loops
// while the transmit queue is full), so:
// - nothing is read or written while no host has the port open (Serial.dtr(), the test gm_log uses) and, with GM_REMOTE_LOG
//   (SQ-03), the module is not subscribed to the log; each line also goes into the module's ring, which never waits;
// - a line is written only if the transmit queue has room for all of it, and the room check and the write happen under one
//   critical section (gm_usb_try_write() in esp_compat.cpp, a few microseconds, once per line, shared with gm_log since T-17), so
//   no other task can use the room in between and the write never reaches the spin loop; if there is no room the task sleeps 3
//   ticks and tries again, at most 4 times, then drops the line (counted in drop=). Lines are at most 110 bytes so that they fit
//   the empty queue;
// - the numbers come from reads that take no lock a control task needs: the marks and counters are plain atomics, each stack
//   is read from just above its MPU guard (gm_fault_traps.h) on a handle noted when the task was created (vTaskGetInfo() for
//   where the stack lies, then a read of the stack, no lock; a few thousand byte compares per task, preemptible; FreeRTOS's
//   uxTaskGetStackHighWaterMark() would read the guard of the running task and fault), the main stack, above its guard, by
//   comparing it with a pattern, the heap with
//   xPortGetFreeHeapSize() and sbrk(0). Those two take newlib's malloc lock, which is vTaskSuspendAll() here, but only to
//   walk the free list (about 20 µs at most) or to read one pointer.
// uxTaskGetSystemState() is not used: it suspends the scheduler while it measures every stack.
#if defined(GM_PLATFORM_STM32) && defined(GM_STM32_DIAG)

#include <Arduino.h>
#include <gm_diag.h>
#include <gm_diag_logic.h>
#include <gm_fault_traps.h>
#include <gm_remote_log.h>
#include <gm_task_watchdog.h>
#include <gm_usb_log.h>
#include <malloc.h>
#include <timers.h>
#include <unistd.h>

#ifndef GM_DIAG_PERIOD_MS
#define GM_DIAG_PERIOD_MS 10000
#endif

static_assert(configTICK_RATE_HZ == 1000, "gaps are logged in milliseconds, which are ticks here");
static_assert(task_watchdog::TASK_COUNT == 7, "add a label to kWatchedLabels for every checked task");

// heap_useNewlib_ST.c: the bytes the heap may use (from the end of .bss to 1 KB below the top of RAM), set by its first _sbrk().
extern "C" uint32_t TotalHeapSize;

std::atomic<uint32_t> gm_diag_gap_max[task_watchdog::TASK_COUNT] = {};
GmDiagAdc gm_diag_adc;

namespace {

using gm_diag_logic::Line;

constexpr const char *kWatchedLabels[task_watchdog::TASK_COUNT] = {"loop", "heater", "tc", "adc", "pump", "brew", "steam"};

// Longest line text, without the CR LF. The USB CDC transmit queue is 4 packets of 64 bytes, 255 usable (2 and 127 by default).
constexpr size_t kMaxText = 108;
constexpr int kWriteAttempts = 4;
constexpr TickType_t kRetryTicks = 3;
constexpr uint32_t kDiagStackBytes = 2048; // no printf here, so little is used; the log shows how much

// FreeRTOS creates these two itself, with the sizes of FreeRTOSConfig_Default.h: configMINIMAL_STACK_SIZE is
// _Min_Stack_Size / 8 words, and the timer task has twice that.
uint32_t idleStackBytes() { return reinterpret_cast<uintptr_t>(&_Min_Stack_Size) / 8u * 4u; }
uint32_t timerStackBytes() { return idleStackBytes() * 2u; }

// ---- The tasks created by the project (gm_xTaskCreate in esp_compat.h) ----------------------------------------------------
struct TaskSlot {
    std::atomic<TaskHandle_t> handle;
    uint32_t stackBytes; // written before `handle`
};
constexpr uint32_t kMaxTasks = 16;
TaskSlot taskSlots[kMaxTasks];
std::atomic<uint32_t> taskSlotsUsed{0};
std::atomic<uint32_t> taskSlotsLost{0};

// ---- The main stack ------------------------------------------------------------------------------------------------------
// The interrupt stack (MSP): the top _Min_Stack_Size (1 KB) of RAM, from _estack down, less its 32 B guard at the bottom,
// which no code may touch. The heap ends below the guard.
volatile uint32_t *mainStackLow() { return reinterpret_cast<volatile uint32_t *>(gm_main_stack_usable_low()); }
uint32_t mainStackWords() {
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&_estack) - gm_main_stack_usable_low()) / 4u;
}

// Fill the main stack with a pattern, from the diagnostics task as its first act. Once the scheduler runs, tasks use their own
// stacks (PSP) and the main stack holds only what interrupts push, so with interrupts masked and no exception active
// (IPSR 0, thread mode on PSP) none of it is live. NMI and the faults do not return, they end in the fail-safe. Masks
// interrupts for about two microseconds, once. Runs within milliseconds of the scheduler starting, before a USB host that
// sees the connection can start enumerating (it waits 100 ms), so the margin covers enumeration, the deepest interrupt use.
bool paintMainStack() {
    bool painted = false;
    const uint32_t primask = __get_PRIMASK();
    __disable_irq();
    if (__get_IPSR() == 0 && (__get_CONTROL() & 2u) != 0) {
        const volatile uint32_t *top = reinterpret_cast<const volatile uint32_t *>(&_estack);
        for (volatile uint32_t *word = mainStackLow(); word < top; ++word)
            *word = gm_diag_logic::MSP_PATTERN;
        painted = true;
    }
    __set_PRIMASK(primask);
    return painted;
}
bool mainStackPainted = false;

// ---- Reporting -----------------------------------------------------------------------------------------------------------
struct Report {
    uint32_t seq = 0;
    uint32_t dropped = 0;
    uint32_t lastMs = 0;
    uint32_t heapMin = UINT32_MAX;
    uint32_t lastConversions = 0;
    uint32_t lastWakes = 0;
    uint32_t lastLateWakes = 0;
    uint32_t gapBoot[task_watchdog::TASK_COUNT] = {};
} report;

char lineBuffer[kMaxText + 3]; // text, CR LF and the NUL of Line; used by the diagnostics task only

// Start a line: "[ms][I][diag] record".
void begin(Line &line, const char *record) {
    line.clear();
    line.chr('[').u32(millis()).str("][I][diag] ").str(record);
}

// Queue the line for USB CDC if the transmit queue has room for all of it, else drop it. Never waits for the host. The room check
// and the write are gm_usb_try_write(), the one that gm_log uses too (T-17); this only adds the retries a low-priority task can
// afford.
void write(Line &line) {
    size_t length = line.size();
    lineBuffer[length++] = '\r';
    lineBuffer[length++] = '\n';
#ifdef GM_REMOTE_LOG
    gm_remote_log_append(lineBuffer, length); // SQ-03: to the module too; never waits, never refuses
#endif
    for (int attempt = 0; attempt < kWriteAttempts; ++attempt) {
        const gm_usb_log::Verdict verdict = gm_usb_try_write(reinterpret_cast<const uint8_t *>(lineBuffer), length);
        if (verdict != gm_usb_log::Verdict::NoRoom)
            return;              // written, or the host closed the port meanwhile (not a drop)
        vTaskDelay(kRetryTicks); // let the USB interrupt drain the queue (64 bytes per millisecond at most)
    }
    ++report.dropped;
}

// The least the task's stack has ever had free, in bytes: the fill FreeRTOS wrote at creation, still untouched, counted from
// the first byte above the task's guard. What lies below (the bytes FreeRTOS checks, the alignment, the guard) is never
// usable, and the running task's guard must not be read.
uint32_t stackMargin(TaskHandle_t handle, uint32_t stackBytes) {
    TaskStatus_t status;
    vTaskGetInfo(handle, &status, pdFALSE, eRunning); // a state other than eInvalid: no lookup, so no scheduler suspension
    const uintptr_t low = reinterpret_cast<uintptr_t>(status.pxStackBase);
    return gm_fault_traps::untouchedBytes(reinterpret_cast<const volatile uint8_t *>(gm_fault_traps::taskUsableLow(low)),
                                          gm_fault_traps::usableBytes(low, stackBytes), gm_fault_traps::STACK_FILL_BYTE);
}

// One " key=a/b" field, on a new line of the same record if it would not fit on this one.
void addField(Line &line, const char *record, const char *label, uint32_t a, uint32_t b) {
    char entryBuffer[40];
    Line entry(entryBuffer, sizeof(entryBuffer));
    entry.field(label, a, b);
    if (line.size() + entry.size() > kMaxText) {
        write(line);
        begin(line, record);
    }
    line.str(entry.c_str());
}

void addTask(Line &line, const char *record, const char *label, TaskHandle_t handle, uint32_t stackBytes) {
    addField(line, record, label, stackMargin(handle, stackBytes), stackBytes);
}

void reportStacks() {
    Line line(lineBuffer, kMaxText + 1);
    begin(line, "stk");
    const uint32_t used = taskSlotsUsed.load(std::memory_order_acquire);
    for (uint32_t i = 0; i < used && i < kMaxTasks; ++i) {
        const TaskHandle_t handle = taskSlots[i].handle.load(std::memory_order_acquire);
        if (handle == nullptr)
            continue;
        char label[gm_diag_logic::MAX_LABEL + 1];
        gm_diag_logic::taskLabel(pcTaskGetName(handle), label);
        addTask(line, "stk", label, handle, taskSlots[i].stackBytes);
    }
    addTask(line, "stk", "idle", xTaskGetIdleTaskHandle(), idleStackBytes());
    addTask(line, "stk", "timer", xTimerGetTimerDaemonTaskHandle(), timerStackBytes());
    write(line);
}

void reportAll() {
    const uint32_t nowMs = millis();
    const uint32_t elapsedMs = nowMs - report.lastMs;
    report.lastMs = nowMs;
    ++report.seq;
    Line line(lineBuffer, kMaxText + 1);

    // sys: n = report number, up = seconds since boot, msp = bytes of the main stack never used, tasks = tasks in the kernel,
    // drop = lines of this task dropped for lack of room, ldrop = log lines (gm_log, any task) dropped for lack of room.
    begin(line, "sys");
    line.field("n", report.seq).field("up", nowMs / 1000u);
    if (mainStackPainted)
        line.field("msp", gm_diag_logic::untouchedBytes(mainStackLow(), mainStackWords(), gm_diag_logic::MSP_PATTERN));
    line.field("tasks", static_cast<uint32_t>(uxTaskGetNumberOfTasks())).field("drop", report.dropped);
    line.field("ldrop", gm_log_dropped());
    if (taskSlotsLost.load(std::memory_order_relaxed) != 0)
        line.field("lost", taskSlotsLost.load(std::memory_order_relaxed));
    write(line);

    // heap: free now, its total, the smallest free seen in any report so far, and the bytes newlib never took from the
    // top of the heap (the arena only grows, so this only shrinks: the heap has never been fuller than total - untouched).
    const uint32_t freeNow = static_cast<uint32_t>(xPortGetFreeHeapSize());
    const uint32_t arena = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(sbrk(0)) - reinterpret_cast<uintptr_t>(&_end));
    const uint32_t total = TotalHeapSize;
    report.heapMin = freeNow < report.heapMin ? freeNow : report.heapMin;
    begin(line, "heap");
    line.field("free", freeNow).field("total", total).field("min", report.heapMin);
    line.field("untouched", arena < total ? total - arena : 0);
    write(line);

    // adc: conversions and wake-ups per second over the interval, the wake-ups later than GM_DIAG_LATE_WAKE_US in it, the
    // longest lateness in it (microseconds), then stalls and errors since boot (updated by the ADC task every 10 s).
    const uint32_t conversions = gm_diag_adc.conversions.load(std::memory_order_relaxed);
    const uint32_t wakes = gm_diag_adc.wakes.load(std::memory_order_relaxed);
    const uint32_t lateWakes = gm_diag_adc.lateWakes.load(std::memory_order_relaxed);
    begin(line, "adc");
    line.field("conv", gm_diag_logic::perSecond(conversions - report.lastConversions, elapsedMs));
    line.field("wake", gm_diag_logic::perSecond(wakes - report.lastWakes, elapsedMs));
    line.field("late", lateWakes - report.lastLateWakes);
    line.field("maxlate", gm_diag_adc.maxLateUs.exchange(0, std::memory_order_relaxed));
    line.field("stall", gm_diag_adc.stalls.load(std::memory_order_relaxed));
    line.field("err", gm_diag_adc.errors.load(std::memory_order_relaxed));
    report.lastConversions = conversions;
    report.lastWakes = wakes;
    report.lastLateWakes = lateWakes;
    write(line);

    // gap: for each task the task watchdog checks, the longest time between two of its marks in the interval and since boot
    // (milliseconds). The supervisor stops the controller when a mark is older than the task's timeout. Seven tasks can
    // outgrow one line, so it wraps as the stack report does.
    begin(line, "gap");
    for (uint8_t task = 0; task < task_watchdog::TASK_COUNT; ++task) {
        const uint32_t window = gm_diag_gap_max[task].exchange(0, std::memory_order_relaxed);
        if (window > report.gapBoot[task])
            report.gapBoot[task] = window;
        addField(line, "gap", kWatchedLabels[task], window, report.gapBoot[task]);
    }
    write(line);

    // stk: per task, the least stack ever free and the stack size, in bytes. Several lines.
    reportStacks();
}

void diagTask(void *) {
    mainStackPainted = paintMainStack();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(GM_DIAG_PERIOD_MS));
#ifdef GM_REMOTE_LOG
        const bool reader = Serial.dtr() || gm_remote_log_subscribed(); // SQ-03: the module reads it too
#else
        const bool reader = Serial.dtr();
#endif
        if (reader) // no host, nothing to read or write; the counters and windows keep accumulating
            reportAll();
    }
}

} // namespace

void gm_diag_register_task(TaskHandle_t handle, uint32_t stackBytes) {
    const uint32_t slot = taskSlotsUsed.fetch_add(1, std::memory_order_relaxed);
    if (slot >= kMaxTasks) {
        taskSlotsLost.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    taskSlots[slot].stackBytes = stackBytes;
    taskSlots[slot].handle.store(handle, std::memory_order_release);
}

void gm_diag_adc_woke(esp_timer_handle_t timer) {
    const int64_t due = gm_esp_timer_deadline(timer);
    if (due <= 0)
        return; // the wake-up from setup(), before any one-shot was armed
    const int64_t late = esp_timer_get_time() - due;
    gm_diag_bump(gm_diag_adc.wakes);
    if (late <= 0)
        return;
    const uint32_t lateUs = late > INT32_MAX ? static_cast<uint32_t>(INT32_MAX) : static_cast<uint32_t>(late);
    if (lateUs > GM_DIAG_LATE_WAKE_US)
        gm_diag_bump(gm_diag_adc.lateWakes);
    if (lateUs > gm_diag_adc.maxLateUs.load(std::memory_order_relaxed))
        gm_diag_adc.maxLateUs.store(lateUs, std::memory_order_relaxed);
}

void gm_diag_start() { xTaskCreate(diagTask, "diag", kDiagStackBytes, nullptr, tskIDLE_PRIORITY, nullptr); }

#endif // GM_PLATFORM_STM32 && GM_STM32_DIAG
