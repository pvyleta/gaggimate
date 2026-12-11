// STM32 port: bring-up diagnostics, built only with -DGM_STM32_DIAG. A task of its own, "diag", at tskIDLE_PRIORITY (below every
// control task, and not in the task watchdog's list) logs stack margins, heap, ADC timing and task-mark gaps every
// GM_DIAG_PERIOD_MS as "[ms][I][diag] <record> key=value ...". What each field means and which values are a problem:
// faults-and-watchdog.md 8. Between reports it samples the task watchdog's marks every GM_DIAG_SAMPLE_MS, which keeps the marks
// themselves plain stores (gm_task_watchdog.h).
//
// It must never block or slow a control task. USBSerial::write() spins while the transmit queue is full and no host reads, so
// it reads and writes nothing while no reader exists, writes a line only if the queue has room for all of it (gm_usb_try_write(),
// one critical section of a few microseconds per line), and takes the numbers from reads that need no lock a control task uses.
#if defined(GM_PLATFORM_STM32) && defined(GM_STM32_DIAG)

#include <Arduino.h>
#include <gm_diag.h>
#include <gm_diag_logic.h>
#include <gm_failsafe.h>
#include <gm_fault_traps.h>
#include <gm_remote_log.h>
#include <gm_task_watchdog.h>
#include <gm_tasks.h>
#include <gm_usb_log.h>
#include <malloc.h>
#include <timers.h>
#include <unistd.h>

#ifndef GM_DIAG_PERIOD_MS
#define GM_DIAG_PERIOD_MS 10000
#endif
// The gap report comes within this of the longest gap between two marks. A sample is seven loads and compares, so even at this
// rate the task takes about 0.1 % of the CPU, and only when nothing else wants to run.
#ifndef GM_DIAG_SAMPLE_MS
#define GM_DIAG_SAMPLE_MS 10
#endif

static_assert(configTICK_RATE_HZ == 1000, "gaps are logged in milliseconds, which are ticks here");

// heap_useNewlib_ST.c: the bytes the heap may use (from the end of .bss to 1 KB below the top of RAM), set by its first _sbrk().
extern "C" uint32_t TotalHeapSize;

GmDiagAdc gm_diag_adc;

namespace {

using gm_diag_logic::Line;

// Longest line text, without the CR LF: a whole line must fit the empty USB CDC transmit queue, which is 4 packets of 64 bytes
// (CDC_TRANSMIT_QUEUE_BUFFER_PACKET_NUMBER in platformio.ini) with 255 bytes usable.
constexpr size_t kMaxText = 108;
constexpr int kWriteAttempts = 4;
constexpr TickType_t kRetryTicks = 3;

// FreeRTOS creates these two itself, with the sizes of FreeRTOSConfig_Default.h: configMINIMAL_STACK_SIZE is
// _Min_Stack_Size / 8 words, and the timer task has twice that.
uint32_t idleStackBytes() { return reinterpret_cast<uintptr_t>(&_Min_Stack_Size) / 8u * 4u; }
uint32_t timerStackBytes() { return idleStackBytes() * 2u; }

// ---- The tasks created by the project (gm_xTaskCreate in esp_compat.h) ----------------------------------------------------
// Each task's handle and stack size are noted at creation, so that the diagnostics task can read a stack without a lock.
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

// Fill the main stack with a pattern, as the diagnostics task's first act; a later read counts the bytes still untouched. Once
// the scheduler runs, tasks use their own stacks (PSP) and the main stack holds only what interrupts push, so with interrupts
// masked and no exception active (IPSR 0, thread mode on PSP) none of it is live. NMI and the faults do not return, they end in
// the fail-safe. Interrupts stay masked for about two microseconds, once. It runs within milliseconds of the scheduler starting,
// before a USB host can start enumerating (it waits 100 ms), so the margin covers enumeration, the deepest interrupt use.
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

char lineBuffer[kMaxText + 3];    // text, CR LF and the NUL of Line; used by the diagnostics task only
gm_diag_logic::MarkAges markAges; // used by the diagnostics task only

// Copy the marks, then read the clock, as the supervisor does (gm_task_watchdog.cpp).
void sampleMarks() {
    uint32_t marks[task_watchdog::TASK_COUNT] = {};
    for (uint8_t task = 0; task < task_watchdog::TASK_COUNT; ++task)
        marks[task] = gm_task_marks[task].load(std::memory_order_relaxed);
    markAges.sample(xTaskGetTickCount(), marks);
}

// Start a line: "[ms][I][diag] record".
void begin(Line &line, const char *record) {
    line.clear();
    line.chr('[').u32(millis()).str("][I][diag] ").str(record);
}

// Queue the line for USB CDC if the transmit queue has room for all of it, else drop it. Never waits for the host. The room check
// and the write happen under one critical section in gm_usb_try_write(), shared with gm_log, so that no other task can take the
// room in between and the write never reaches USBSerial's spin loop. This only adds the retries a low-priority task can afford:
// with no room it sleeps kRetryTicks and tries again, up to kWriteAttempts times, then counts the line in drop=.
void write(const Line &line) {
    size_t length = line.size();
    lineBuffer[length++] = '\r';
    lineBuffer[length++] = '\n';
#ifdef GM_REMOTE_LOG
    gm_remote_log_append(lineBuffer, length); // to the module's log ring too; never waits, never refuses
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
// the first byte above the task's guard (gm_fault_traps.h). What lies below (the bytes FreeRTOS checks, the alignment, the
// guard) is never usable, and the running task's guard must not be read. That is why FreeRTOS's
// uxTaskGetStackHighWaterMark() is not used (it would read the running task's guard and fault), nor uxTaskGetSystemState() (it
// suspends the scheduler while it measures every stack). This read takes no lock and is preemptible.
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
    // xPortGetFreeHeapSize() and sbrk(0) take newlib's malloc lock, which is vTaskSuspendAll() here, but only to walk the free
    // list (about 20 us at most) or to read one pointer.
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

    // gap: for each task the task watchdog checks, the oldest its mark was seen in the interval and since boot (milliseconds),
    // which is the longest time between two of its marks to within GM_DIAG_SAMPLE_MS. The supervisor stops the controller when
    // a mark is older than the task's timeout. Seven tasks can outgrow one line, so it wraps as the stack report does.
    begin(line, "gap");
    for (uint8_t task = 0; task < task_watchdog::TASK_COUNT; ++task) {
        const uint32_t window = markAges.take(task);
        if (window > report.gapBoot[task])
            report.gapBoot[task] = window;
        addField(line, "gap", task_watchdog::LABELS[task], window, report.gapBoot[task]);
    }
    write(line);

    // stk: per task, the least stack ever free and the stack size, in bytes. Several lines.
    reportStacks();
}

void diagTask(void *) {
    mainStackPainted = paintMainStack();
    TickType_t lastSample = xTaskGetTickCount();
    TickType_t lastReport = lastSample;
    for (;;) {
        // Every GM_DIAG_SAMPLE_MS of the tick, or as soon after as the busier tasks let this one run.
        xTaskDelayUntil(&lastSample, pdMS_TO_TICKS(GM_DIAG_SAMPLE_MS));
        sampleMarks();
        if (xTaskGetTickCount() - lastReport < pdMS_TO_TICKS(GM_DIAG_PERIOD_MS))
            continue;
        lastReport = xTaskGetTickCount();
#ifdef GM_REMOTE_LOG
        const bool reader = Serial.dtr() || gm_remote_log_subscribed(); // a terminal with the port open, or the module
#else
        const bool reader = Serial.dtr(); // the test gm_log uses for "a host has the port open"
#endif
        if (reader) // no reader, nothing to read or write; the counters and windows keep accumulating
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

void gm_diag_start() {
    if (!gm_tasks::create(gm_tasks::DIAG, diagTask))
        gm_failsafe_stop(GM_FAULT_MALLOC); // out of memory, as vApplicationMallocFailedHook treats it
}

#endif // GM_PLATFORM_STM32 && GM_STM32_DIAG
