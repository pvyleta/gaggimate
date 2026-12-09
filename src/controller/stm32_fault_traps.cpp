// STM32 port: traps that turn silent memory and arithmetic errors into faults (gm_fault_traps.h). Each fault then ends in the
// fail-safe stop (stm32_failsafe.cpp): outputs off, a post-mortem record, and the watchdog's reset. What each trap catches, the
// region map and why no fault in a fault handler can lock the chip up with the outputs on: docs/fork/STM32-PORT.md section 14.
#ifdef GM_PLATFORM_STM32

#include <Arduino.h>
#include <gm_fault_traps.h>
#include <gm_fault_traps_logic.h>

namespace ft = gm_fault_traps;

extern "C" {
extern const uint32_t g_pfnVectors[]; // startup_stm32f411xe.s: the vector table this image was linked with
}

namespace {

// Written by the task switch, read by a stop. 0 and nullptr until the scheduler has switched a task in.
volatile uintptr_t taskGuard = 0;
const char *volatile taskName = nullptr;
// 0 if the main stack has no guard.
uintptr_t mainGuard = 0;
bool mpuOn = false;

uintptr_t mainStackLow() { return reinterpret_cast<uintptr_t>(&_estack) - reinterpret_cast<uintptr_t>(&_Min_Stack_Size); }

void setRegion(uint32_t region, uintptr_t base, uint32_t rasr) {
    MPU->RNR = region;
    MPU->RBAR = base;
    MPU->RASR = rasr;
}

} // namespace

// The MPU regions (gm_fault_traps_logic.h), with the default memory map behind them for everything else (PRIVDEFENA; all code
// here runs privileged, and the FreeRTOS port in use has no MPU support of its own):
// 0. 0x20000000 to 0x3FFFFFFF, SRAM and its bit-band alias: read and write as before, never executed. No code runs from RAM in
//    this image (no .RamFunc), and the bootloader is reached through a reset, which turns the MPU off.
// 1. 0x00000000 to 0x07FFFFFF: no access. With BOOT0 low the chip mirrors flash at address 0, so without this guard a read
//    through a null pointer returns the bootloader's bytes and a call through one runs them. Nothing reads that alias once VTOR
//    holds the vector table's flash address; vector fetches bypass the MPU in any case.
// 2. The lowest 32 B of the main stack: no access. Interrupts, and setup() before the scheduler, use the main stack; below it
//    lies the top of the heap.
// 3. 32 B near the low end of the running task's stack: no access. Moved at every task switch.
// MPU_CTRL.HFNMIENA stays clear: the MPU is off while HardFault or NMI runs, so neither handler can fault on a guard and lock
// the chip up.
void gm_fault_traps_enable() {
    // The vector table this image was linked with. The core's SystemInit() writes the same address already, but the null
    // guard below leaves address 0 unreadable, and FreeRTOS reads the first stack pointer through VTOR when the scheduler
    // starts (prvPortStartFirstTask in its port.c). It is set here, where the guard depends on it.
    SCB->VTOR = reinterpret_cast<uintptr_t>(g_pfnVectors);

    // MemManage, BusFault and UsageFault, each through its own vector, so that the post-mortem names the fault instead of an
    // escalated HardFault. At priority 0, the reset value, written so that nothing can have changed it: no interrupt holds
    // them off, and the kernel's critical sections (BASEPRI, priority 5 and below) never mask them. With interrupts disabled
    // (PRIMASK) a fault still escalates to HardFault, which ends in the same stop.
    NVIC_SetPriority(MemoryManagement_IRQn, 0);
    NVIC_SetPriority(BusFault_IRQn, 0);
    NVIC_SetPriority(UsageFault_IRQn, 0);
    SCB->SHCSR |= SCB_SHCSR_MEMFAULTENA_Msk | SCB_SHCSR_BUSFAULTENA_Msk | SCB_SHCSR_USGFAULTENA_Msk;

    // SDIV and UDIV by zero fault (UsageFault, DIVBYZERO) instead of returning 0. On the ESP32, the platform the controller
    // code is written for, an integer division by zero already raises an exception. Unaligned accesses stay allowed: nanopb and
    // packed structures make them on purpose, and the Cortex-M4 does them in hardware.
    SCB->CCR |= SCB_CCR_DIV_0_TRP_Msk;

    const uint32_t regions = (MPU->TYPE & MPU_TYPE_DREGION_Msk) >> MPU_TYPE_DREGION_Pos;
    if (regions < ft::REGIONS_USED)
        return; // a chip without an MPU of 8 regions; the F411 has one
    MPU->CTRL = 0;
    __DSB();
    __ISB();
    setRegion(ft::REGION_SRAM, ft::SRAM_AREA_BASE, ft::sramNoExecuteRasr(ft::SRAM_AREA_BYTES));
    setRegion(ft::REGION_NULL, ft::NULL_GUARD_BASE, ft::noAccessRasr(ft::NULL_GUARD_BYTES));
    // The heap ends where the main stack begins once the scheduler runs (heap_useNewlib_ST.c keeps _Min_Stack_Size below
    // _estack for it), so the guard lies above any memory the heap hands out. Before the scheduler the heap may grow up to the
    // stack pointer itself; the allocations made then (the first tasks' stacks) end far below the main stack, and one that
    // reached the guard would fault at its first use instead of overwriting the stack.
    mainGuard = ft::mainGuardBase(reinterpret_cast<uintptr_t>(&_estack), reinterpret_cast<uintptr_t>(&_Min_Stack_Size));
    setRegion(ft::REGION_MAIN_STACK, mainGuard, mainGuard != 0 ? ft::noAccessRasr(ft::GUARD_BYTES) : 0u);
    for (uint32_t region = ft::REGION_TASK_STACK; region < regions; ++region)
        setRegion(region, 0, 0); // off: the first task switch sets the task guard, and no other region is used
    mpuOn = true;
    MPU->CTRL = MPU_CTRL_ENABLE_Msk | MPU_CTRL_PRIVDEFENA_Msk;
    __DSB();
    __ISB();
}

// In FreeRTOS's vTaskSwitchContext(), from the PendSV handler (or once from vTaskStartScheduler()), with the kernel's
// interrupts masked. A few register writes: the guard moves to the stack of the task about to run.
extern "C" void gm_stack_guard_switch_in(const void *stackLow, const char *name) {
    if (!mpuOn)
        return;
    const uintptr_t base = ft::taskGuardBase(reinterpret_cast<uintptr_t>(stackLow));
    taskGuard = base;
    taskName = name;
    setRegion(ft::REGION_TASK_STACK, base, ft::noAccessRasr(ft::GUARD_BYTES));
    __DSB(); // in place before the switch returns into the task; the exception return completes the synchronisation
}

void gm_fault_traps_stop() {
    MPU->CTRL = 0;
    __DSB();
    __ISB();
}

ft::Guard gm_fault_traps_guard(uint32_t cfsr, uint32_t mmfar, const char **name) {
    const ft::Guard hit = ft::guardHit(cfsr, mmfar, taskGuard, mainGuard);
    *name = hit == ft::Guard::TASK ? taskName : nullptr;
    return hit;
}

uintptr_t gm_main_stack_usable_low() { return mainGuard != 0 ? mainGuard + ft::GUARD_BYTES : mainStackLow(); }

// The run-time library's 64-bit division (__aeabi_uldivmod, __aeabi_ldivmod) has no hardware instruction to trap: given a
// divisor of 0 it calls one of these, as a tail call, and returns what is left in r0 to r3, by default a quiet 0 or all ones.
// Here they divide by zero in hardware, which faults like a 32-bit division once the trap is on, with the stacked LR in the
// code that divided. Before that (static constructors) the division gives 0 into the scratch register ip, and they return
// with r0 to r3 as the default does. Naked: ip needs no saving.
extern "C" __attribute__((naked, used)) void __aeabi_ldiv0(void) {
    __asm volatile("mov ip, #0\n\t"
                   "udiv ip, ip, ip\n\t"
                   "bx lr");
}
extern "C" void __aeabi_idiv0(void) __attribute__((alias("__aeabi_ldiv0")));

#endif // GM_PLATFORM_STM32
