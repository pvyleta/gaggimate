#pragma once
// STM32 port: the pure parts of the fault traps (gm_fault_traps.h, gm_fault_traps.cpp), free of the device
// headers so that test/fork/test_fault_traps_logic can run them on the host: the MPU region encodings, where the stack guards
// lie, which guard a faulting address hit, and the stack margin the diagnostics report once a guard sits in a stack. Why each
// trap exists and what it costs: fork/docs/STM32-PORT.md section 14.
//
// Register layouts are ARMv7-M's (ARM DDI 0403, B3.5 "Protected Memory System Architecture"): an MPU region is a power of two
// from 32 B to 4 GB, aligned to its own size, and where two regions overlap the higher region number decides. Everything here
// is constexpr, for the static_asserts and the traps' set-up, except the stack scan in gm_fault_traps_logic.cpp.
#include <stddef.h>
#include <stdint.h>

// FreeRTOS.h includes its config inside an extern "C" block, and the config reaches this header (STM32FreeRTOSConfig.h,
// gm_fault_traps.h). Without this, untouchedBytes() would get C linkage in the firmware and C++ linkage in the host tests.
extern "C++" {
namespace gm_fault_traps {

// ---- MPU region attribute and size register (MPU_RASR) -------------------------------------------------------------------
inline constexpr uint32_t RASR_ENABLE = 1u;
inline constexpr uint32_t RASR_SIZE_SHIFT = 1;
inline constexpr uint32_t RASR_B = 1u << 16;
inline constexpr uint32_t RASR_C = 1u << 17;
inline constexpr uint32_t RASR_S = 1u << 18;
inline constexpr uint32_t RASR_TEX_SHIFT = 19;
inline constexpr uint32_t RASR_AP_SHIFT = 24;
inline constexpr uint32_t RASR_XN = 1u << 28;
inline constexpr uint32_t AP_NO_ACCESS = 0u; // privileged and unprivileged: every read, write and fetch faults
inline constexpr uint32_t AP_FULL_ACCESS = 3u;

// The SIZE field for a region of `bytes`: log2(bytes) - 1. 0 if `bytes` is not a power of two from 32 B to 4 GB, which no
// valid region has (SIZE 0 to 3 are reserved).
constexpr uint32_t sizeField(uint64_t bytes) {
    if (bytes < 32u || bytes > (uint64_t{1} << 32) || (bytes & (bytes - 1u)) != 0)
        return 0;
    uint32_t log2 = 0;
    while ((uint64_t{1} << log2) < bytes)
        ++log2;
    return log2 - 1u;
}

// A region the MPU can describe: a valid size, and a base aligned to it.
constexpr bool regionValid(uint64_t base, uint64_t bytes) {
    return sizeField(bytes) != 0 && base % bytes == 0 && base + bytes <= (uint64_t{1} << 32);
}

// Nothing may read, write or execute here.
constexpr uint32_t noAccessRasr(uint64_t bytes) {
    return RASR_XN | (AP_NO_ACCESS << RASR_AP_SHIFT) | (sizeField(bytes) << RASR_SIZE_SHIFT) | RASR_ENABLE;
}

// The SRAM part of the memory map as the default map describes it (normal memory, write-back write-allocate, not shared,
// read and write), except that nothing executes from it.
constexpr uint32_t sramNoExecuteRasr(uint64_t bytes) {
    return RASR_XN | (AP_FULL_ACCESS << RASR_AP_SHIFT) | (1u << RASR_TEX_SHIFT) | RASR_C | RASR_B |
           (sizeField(bytes) << RASR_SIZE_SHIFT) | RASR_ENABLE;
}

// ---- The regions ---------------------------------------------------------------------------------------------------------
// Overlaps go to the higher number, so the two stack guards, which lie inside SRAM, come after the SRAM region.
enum Region : uint8_t {
    REGION_SRAM = 0,       // 0x20000000 to 0x3FFFFFFF: SRAM and its bit-band alias, read and write, never executed
    REGION_NULL = 1,       // 0x00000000 to 0x07FFFFFF: the boot alias of flash and the reserved space up to flash, no access
    REGION_MAIN_STACK = 2, // the lowest 32 B of the main stack (interrupts, and setup() before the scheduler), no access
    REGION_TASK_STACK = 3, // 32 B near the low end of the running task's stack, moved at every task switch, no access
    REGIONS_USED = 4
};

inline constexpr uint32_t SRAM_AREA_BASE = 0x20000000u;
inline constexpr uint64_t SRAM_AREA_BYTES = 0x20000000u; // 512 MB, the whole SRAM part of the ARMv7-M memory map
inline constexpr uint32_t NULL_GUARD_BASE = 0x00000000u;
inline constexpr uint64_t NULL_GUARD_BYTES = 0x08000000u; // everything below the flash at 0x08000000
static_assert(regionValid(SRAM_AREA_BASE, SRAM_AREA_BYTES), "the SRAM region is not one the MPU can describe");
static_assert(regionValid(NULL_GUARD_BASE, NULL_GUARD_BYTES), "the null guard is not one the MPU can describe");

// ---- Stack guards --------------------------------------------------------------------------------------------------------
// The smallest region: 32 B, aligned to 32 B. A push or a store that reaches it faults before it lands.
inline constexpr uint32_t GUARD_BYTES = 32;
// FreeRTOS's stack check (configCHECK_FOR_STACK_OVERFLOW 2) reads the lowest 16 bytes of a stack at every switch away from
// the task. They stay below the guard, readable, and keep catching a frame large enough to jump over the guard.
inline constexpr uint32_t CHECK_BYTES = 16;
// The byte FreeRTOS fills a new task's stack with (tskSTACK_FILL_BYTE in its tasks.c, not exported).
inline constexpr uint8_t STACK_FILL_BYTE = 0xA5u;

// The guard of a task whose stack starts at `stackLow` (pxStack, its lowest address): the first 32 B boundary at least
// CHECK_BYTES above it. The task loses 48 to 72 B of its stack: the check bytes, the alignment and the guard.
constexpr uintptr_t taskGuardBase(uintptr_t stackLow) {
    return (stackLow + CHECK_BYTES + GUARD_BYTES - 1u) & ~static_cast<uintptr_t>(GUARD_BYTES - 1u);
}
// The lowest byte of that stack the task can still use.
constexpr uintptr_t taskUsableLow(uintptr_t stackLow) { return taskGuardBase(stackLow) + GUARD_BYTES; }

// The main stack's guard: its lowest 32 B. The linker reserves the main stack as the top `stackBytes` of RAM, below
// `stackTop` (_estack), and once the scheduler runs the heap stops at the same address. 0 if that address is not one a guard
// can start at, and then there is no guard.
constexpr uintptr_t mainGuardBase(uintptr_t stackTop, uint32_t stackBytes) {
    const uintptr_t low = stackTop - stackBytes;
    return stackBytes >= 2u * GUARD_BYTES && low % GUARD_BYTES == 0 ? low : 0;
}

// True if `address` lies in the guard that starts at `guardBase` (0: no guard).
constexpr bool inGuard(uint32_t address, uintptr_t guardBase) {
    return guardBase != 0 && address >= guardBase && address - guardBase < GUARD_BYTES;
}

// ---- What a MemManage fault says ----------------------------------------------------------------------------------------
inline constexpr uint32_t CFSR_IACCVIOL = 1u << 0;  // an instruction fetch the MPU refused (execute-never, no access)
inline constexpr uint32_t CFSR_DACCVIOL = 1u << 1;  // a load or store the MPU refused; MMFAR holds the address
inline constexpr uint32_t CFSR_MSTKERR = 1u << 4;   // the exception entry could not push its frame (a guard)
inline constexpr uint32_t CFSR_MMARVALID = 1u << 7; // MMFAR is valid
inline constexpr uint32_t CFSR_STKERR = 1u << 12;   // the same as MSTKERR, for a bus error
inline constexpr uint32_t CFSR_DIVBYZERO = 1u << 25;

enum class Guard : uint8_t { NONE, TASK, MAIN };

// Which stack guard a fault hit, from the fault status: only a load or store with a valid address can name one.
constexpr Guard guardHit(uint32_t cfsr, uint32_t mmfar, uintptr_t taskGuard, uintptr_t mainGuard) {
    if ((cfsr & (CFSR_DACCVIOL | CFSR_MMARVALID)) != (CFSR_DACCVIOL | CFSR_MMARVALID))
        return Guard::NONE;
    if (inGuard(mmfar, taskGuard))
        return Guard::TASK;
    if (inGuard(mmfar, mainGuard))
        return Guard::MAIN;
    return Guard::NONE;
}

// ---- The diagnostics' stack margin -----------------------------------------------------------------------------------------
// How many bytes from `low` up still hold `fill`, at most `bytes`: how far a stack that grows down from `low + bytes` has never
// come. The diagnostics count from the first usable byte above a guard, so the guard itself, which no code may read, is never
// read, and the margin is what the task can still use.
uint32_t untouchedBytes(const volatile uint8_t *low, uint32_t bytes, uint8_t fill);

// The bytes of a task's stack of `stackBytes` from `stackLow` that lie above its guard: what untouchedBytes() may scan.
constexpr uint32_t usableBytes(uintptr_t stackLow, uint32_t stackBytes) {
    const uintptr_t usable = taskUsableLow(stackLow);
    return usable - stackLow < stackBytes ? static_cast<uint32_t>(stackLow + stackBytes - usable) : 0u;
}

} // namespace gm_fault_traps
} // extern "C++"
