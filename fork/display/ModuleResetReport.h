#ifndef MODULE_RESET_REPORT_H
#define MODULE_RESET_REPORT_H

// Why the module last restarted, as one line of the controller log (ControllerLog), so it can be read over Wi-Fi like the
// BlackPill's own [boot] line. Pure: the caller reads esp_reset_reason(), esp_rom_get_reset_reason() and the core dump
// summary on the target; host tests in test/fork/test_module_reset_report.

#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace gm {

// The values of ESP-IDF's esp_reset_reason_t (esp_system.h). ControllerLog.cpp checks them with static_asserts.
enum ModuleResetReason : int {
    MODULE_RESET_UNKNOWN = 0,
    MODULE_RESET_POWERON = 1,
    MODULE_RESET_EXT = 2,
    MODULE_RESET_SW = 3,
    MODULE_RESET_PANIC = 4,
    MODULE_RESET_INT_WDT = 5,
    MODULE_RESET_TASK_WDT = 6,
    MODULE_RESET_WDT = 7,
    MODULE_RESET_DEEPSLEEP = 8,
    MODULE_RESET_BROWNOUT = 9,
    MODULE_RESET_SDIO = 10,
};

inline const char *moduleResetReasonName(int reason) {
    switch (reason) {
    case MODULE_RESET_POWERON:
        return "power-on";
    case MODULE_RESET_EXT:
        return "external pin";
    case MODULE_RESET_SW:
        return "software restart";
    case MODULE_RESET_PANIC:
        return "panic";
    case MODULE_RESET_INT_WDT:
        return "interrupt watchdog";
    case MODULE_RESET_TASK_WDT:
        return "task watchdog";
    case MODULE_RESET_WDT:
        return "other watchdog";
    case MODULE_RESET_DEEPSLEEP:
        return "deep sleep";
    case MODULE_RESET_BROWNOUT:
        return "brownout";
    case MODULE_RESET_SDIO:
        return "SDIO";
    default:
        return "unknown";
    }
}

// The cause that the panic handler puts in the core dump: the processor's own EXCCAUSE, or 64 and ESP-IDF's number for a panic of
// its own (panic_reason.h). Empty for the rare ones, whose number is enough to look them up.
inline const char *moduleCrashCauseName(uint32_t cause) {
    switch (cause) {
    case 0:
        return " (illegal instruction)";
    case 28:
        return " (read of a bad address)";
    case 29:
        return " (abort or write to a bad address)"; // panic_abort() stops the chip with a write to address 0
    case 64 + 1:
        return " (stack overflow)"; // a debug exception: these builds set no watchpoint but the one at each stack's end
    case 64 + 5:
    case 64 + 6:
        return " (interrupt watchdog)";
    case 64 + 7:
        return " (flash read during a write)";
    default:
        return "";
    }
}

// What the coredump partition holds. `task` may be null when the summary could not be read.
struct ModuleCoreDump {
    bool present = false;
    uint32_t bytes = 0;
    bool summarised = false;
    const char *task = nullptr;
    uint32_t pc = 0;
    uint32_t cause = 0;
};

// Writes, for example, "reset=brownout (9), cpu0 9, cpu1 9; no core dump" or
// "reset=panic (4), cpu0 12, cpu1 12; core dump 9532 B, task loopTask, pc 0x42001234, cause 65 (stack overflow)". `cpu0` and
// `cpu1` are the chip's own reset causes (soc_reset_reason_t). Returns the length written, or a negative value if nothing fits.
inline int formatModuleResetReport(char *out, size_t cap, int reason, unsigned cpu0, unsigned cpu1, const ModuleCoreDump &dump) {
    if (out == nullptr || cap == 0)
        return -1;
    int used = snprintf(out, cap, "reset=%s (%d), cpu0 %u, cpu1 %u; ", moduleResetReasonName(reason), reason, cpu0, cpu1);
    if (used < 0 || static_cast<size_t>(used) >= cap)
        return -1;
    int more;
    if (!dump.present) {
        more = snprintf(out + used, cap - used, "no core dump");
    } else if (!dump.summarised) {
        more = snprintf(out + used, cap - used, "core dump %lu B (no summary)", static_cast<unsigned long>(dump.bytes));
    } else {
        more = snprintf(out + used, cap - used, "core dump %lu B, task %s, pc 0x%08lx, cause %lu%s",
                        static_cast<unsigned long>(dump.bytes), dump.task != nullptr && dump.task[0] != '\0' ? dump.task : "?",
                        static_cast<unsigned long>(dump.pc), static_cast<unsigned long>(dump.cause),
                        moduleCrashCauseName(dump.cause));
    }
    if (more < 0 || static_cast<size_t>(used + more) >= cap)
        return -1;
    return used + more;
}

} // namespace gm

#endif // MODULE_RESET_REPORT_H
