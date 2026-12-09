#pragma once
// STM32 port: traps that turn silent memory and arithmetic errors into faults, so that they end in the fail-safe stop
// (gm_failsafe.h) with the outputs off instead of running on with bad data. Implemented in
// src/controller/stm32_fault_traps.cpp; the pure parts are in gm_fault_traps_logic.h; why each one, and what it costs, is in
// docs/fork/STM32-PORT.md section 14.
//
// - An integer division by zero faults (CCR.DIV_0_TRP) instead of returning 0, as on the ESP32.
// - The MPU makes everything below flash unreadable, so a read through a null pointer faults instead of returning the
//   bootloader's bytes from the flash alias at address 0; SRAM execute-never, so a corrupted function pointer into RAM faults
//   at once; and 32 B guards at the bottom of the main stack and of the running task's stack, so an overflow faults at the
//   instruction that reaches the guard, not later at a task switch.
// - MemManage, BusFault and UsageFault are enabled, so the post-mortem names the fault instead of an escalated HardFault.
//
// Declared in plain C because FreeRTOS's task switch (tasks.c, through STM32FreeRTOSConfig.h) calls the switch hook.

#ifndef __ASSEMBLER__
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// setup(), early, before anything that could fault: the vector table, the fault enables, the division trap and the MPU.
void gm_fault_traps_enable(void);

// FreeRTOS's traceTASK_SWITCHED_IN(), in the context switch: move the task guard to the stack of the task that runs next.
// `stackLow` is its lowest address (pxStack), `name` its name in its task control block.
void gm_stack_guard_switch_in(const void *stackLow, const char *name);

#ifdef __cplusplus
}

#include "gm_fault_traps_logic.h"

// The fail-safe stop, after the outputs are off and before it reads memory it cannot trust: turn the MPU off, so that no read
// of a stacked frame or a name can fault on a guard. Nothing runs after a stop but its spin.
void gm_fault_traps_stop();

// Which stack guard a fault hit, from the fault status at the stop. For the running task's guard, `taskName` is set to the
// name in its task control block, which the caller reads only if it lies in RAM.
gm_fault_traps::Guard gm_fault_traps_guard(uint32_t cfsr, uint32_t mmfar, const char **taskName);

// The lowest byte of the main stack that code may use: above its guard once the traps are on. For the diagnostics, which
// paint and read the main stack and must not touch the guard.
uintptr_t gm_main_stack_usable_low();
#endif // __cplusplus
#endif // __ASSEMBLER__
