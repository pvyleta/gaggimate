#pragma once
// The pure parts of the fault post-mortem (gm_postmortem.h, gm_postmortem.cpp and gm_failsafe.cpp), free
// of FreeRTOS, Arduino and the device headers so that test/fork/test_postmortem_logic can run them on the host: the layout of the
// record, its checksum, what the stop and each boot do to it, the address check the stop makes before it reads memory it cannot
// trust, the reset-flag and reason names, the report lines, and when to send them (fork/docs/STM32-PORT.md section 11).
//
// The record is WORDS 32-bit words kept in the RTC backup registers (BKP0R up), which a system reset (watchdog, software,
// NRST pin, brown-out) leaves alone and only a backup-domain reset clears. Every function here works on a `volatile uint32_t *`
// so that the firmware passes the registers themselves (no copy on the stopping stack) and the tests pass an array. The
// functions with a body of more than one line are in gm_postmortem_logic.cpp.
#include <stddef.h>
#include <stdint.h>

#include "gm_diag_logic.h"          // Line
#include "gm_failsafe.h"            // GM_FAULT_*
#include "gm_task_watchdog_logic.h" // task_watchdog::TASK_COUNT

namespace gm_postmortem {

using gm_diag_logic::Line;

// ---- The record ------------------------------------------------------------------------------------------------------------
enum Word : uint8_t {
    MAGIC = 0,
    REASON, // GM_FAULT_*
    DETAIL, // task stall: the task_watchdog::Task; an exception: its EXC_RETURN (which stack, FPU frame or not); else 0
    IPSR,   // the exception active at the stop: 0 in a task, 2 NMI, 3 HardFault, 16 + n for interrupt n
    PC,     // an exception: the stacked PC (the faulting instruction, for a precise fault); else the stop's return address
    LR,     // an exception: the stacked LR; else 0
    CFSR,   // SCB->CFSR, HFSR, MMFAR and BFAR at the stop
    HFSR,
    MMFAR,
    BFAR,
    NAME0, // stack overflow: the first 8 characters of the task's name, little-endian; a fault on a stack guard: the stack's
           // name ("msp" for the main stack); else 0
    NAME1,
    UPTIME_MS, // milliseconds from boot to the stop (the HAL tick)
    STOPS,     // stops recorded since a host last saw a record; only the last one's details are kept
    BOOTS,     // boots that have found this record, the current one included
    SEEN,      // 1 once the report has been queued for a host; the next boot then clears the record
    CHECK,     // checksum() of the words above
    WORDS
};

inline constexpr uint32_t MAGIC_VALUE = 0x474D5031u; // "GMP1"; a new layout gets a new value

// FNV-1a over the bytes of every word before CHECK. Backup registers come up zero after a backup-domain reset and could hold
// anything if the backup supply sagged; a record counts only with the magic and this checksum both right.
uint32_t checksum(const volatile uint32_t *w);

inline bool valid(const volatile uint32_t *w) { return w[MAGIC] == MAGIC_VALUE && w[CHECK] == checksum(w); }

void clear(volatile uint32_t *w);

// What the stop knows. Filled and written with interrupts masked, after the outputs are off.
struct Stop {
    uint32_t reason = 0;
    uint32_t detail = 0;
    uint32_t ipsr = 0;
    uint32_t pc = 0;
    uint32_t lr = 0;
    uint32_t cfsr = 0;
    uint32_t hfsr = 0;
    uint32_t mmfar = 0;
    uint32_t bfar = 0;
    uint32_t name0 = 0;
    uint32_t name1 = 0;
    uint32_t uptimeMs = 0;
};

// The stop: replace the record with this one. STOPS counts on from a record no host has seen yet, else starts at 1.
void record(volatile uint32_t *w, const Stop &s);

// Each boot, before anything can stop: a record that is not valid, or that a host saw in an earlier boot, is cleared and
// nothing is reported; else this boot is counted in it and it is reported. Returns true if there is a record to report.
bool onBoot(volatile uint32_t *w);

// The report reached a host (queued while a terminal had the port open). The record stays for the rest of this boot and is
// cleared by the next one.
void markSeen(volatile uint32_t *w);

// ---- Reading memory the stop cannot trust ----------------------------------------------------------------------------------
// True if [address, address + bytes) lies within [low, high). The stop reads a stacked frame or a task name only if this holds
// for RAM, so a damaged stack pointer cannot make it fault (the stop turns the MPU off first, and then RAM reads cannot fault).
inline bool within(uintptr_t address, size_t bytes, uintptr_t low, uintptr_t high) {
    return address >= low && address <= high && bytes <= high - address;
}

// The 8-word exception frame (r0, r1, r2, r3, r12, lr, pc, xpsr) is word-aligned.
inline constexpr size_t FRAME_BYTES = 32;
inline constexpr uint8_t FRAME_LR = 5;
inline constexpr uint8_t FRAME_PC = 6;
inline bool frameReadable(uintptr_t frame, uintptr_t ramLow, uintptr_t ramHigh) {
    return frame % 4u == 0 && within(frame, FRAME_BYTES, ramLow, ramHigh);
}

// False if the exception entry could not push its frame (CFSR MSTKERR or STKERR: the stack pointer was at a stack guard or
// outside memory). The entry then gives up part way, and the words where the frame should be are not the PC and LR.
inline constexpr uint32_t CFSR_STACKING_ERRORS = (1u << 4) | (1u << 12);
inline bool frameStacked(uint32_t cfsr) { return (cfsr & CFSR_STACKING_ERRORS) == 0; }

// Up to 8 characters of a name, stopping at the NUL, packed little-endian into two words.
void packName(const volatile char *name, uint32_t &w0, uint32_t &w1);

// Back to text, anything that is not printable non-space ASCII shown as '_'. `out` holds 9 characters.
void unpackName(uint32_t w0, uint32_t w1, char (&out)[9]);

// ---- Names -----------------------------------------------------------------------------------------------------------------
// RCC_CSR reset flags on the STM32F4 (gm_postmortem.cpp checks them against the device header). Every internal reset also
// pulls NRST low, so PIN comes with each of the others, and a power-on sets POR and BOR together.
inline constexpr uint32_t RESET_BOR = 1u << 25;
inline constexpr uint32_t RESET_PIN = 1u << 26;
inline constexpr uint32_t RESET_POR = 1u << 27;
inline constexpr uint32_t RESET_SOFTWARE = 1u << 28;
inline constexpr uint32_t RESET_IWDG = 1u << 29;
inline constexpr uint32_t RESET_WWDG = 1u << 30;
inline constexpr uint32_t RESET_LOW_POWER = 1u << 31;
inline constexpr uint32_t RESET_FLAGS = 0xFE000000u;

const char *reasonName(uint32_t reason);

// Entered through an exception vector, so PC, LR and DETAIL come from the stacked frame.
inline bool isException(uint32_t reason) {
    return reason == GM_FAULT_HARD || reason == GM_FAULT_BUS || reason == GM_FAULT_USAGE || reason == GM_FAULT_MEMMANAGE ||
           reason == GM_FAULT_NMI || reason == GM_FAULT_UNUSED_VECTOR;
}

// The task watchdog's tasks, in task_watchdog::Task order (the same labels as the diagnostics' gap record).
static_assert(task_watchdog::TASK_COUNT == 7, "add a label for every checked task");
const char *stalledTaskName(uint32_t task);

// ---- The report ------------------------------------------------------------------------------------------------------------
// Longest line text, without the CR LF; the longest lines (the stop's fields, an exception's registers) stay under 150 bytes.
inline constexpr size_t MAX_TEXT = 200;

Line &hex(Line &line, uint32_t value);
inline Line &hexField(Line &line, const char *key, uint32_t value) { return hex(line.chr(' ').str(key).chr('='), value); }

// The lines of the report: the reset cause, the last stop (or "stop=none"), and for an exception its registers.
inline uint8_t lineCount(const volatile uint32_t *record) { return record != nullptr && isException(record[REASON]) ? 3 : 2; }

// Line `index` of the report, in the log's format: "[ms][L][boot] ...". `record` is the copy taken at boot, or nullptr.
void formatLine(Line &line, uint8_t index, uint32_t nowMs, uint32_t resetFlags, const volatile uint32_t *record);

// When to send the report: all of it each time a terminal opens the port, one line after another, a line again later if the
// transmit queue had no room for it. The reporting task calls poll() with the port state; while it returns true it writes
// line next() and calls written() if the line was queued.
class Pacer {
  public:
    bool poll(bool hostOpen, uint8_t lines);
    uint8_t next() const { return _next; }
    void written() { ++_next; }

  private:
    bool _open = false;
    uint8_t _next = 0;
};

} // namespace gm_postmortem
