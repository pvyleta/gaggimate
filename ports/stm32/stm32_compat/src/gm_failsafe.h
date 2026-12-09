#pragma once
// STM32 port: the single stop that every fault path ends in. Implemented in src/controller/stm32_failsafe.cpp, which owns
// the list of outputs (GAGGIUINO_V3_OUTPUTS in lib/GaggiMateController/src/GaggiuinoV3Outputs.h). Declared here, in plain C,
// because the core's Error_Handler (hal_conf_extra.h) and FreeRTOS's configASSERT (STM32FreeRTOSConfig.h) are compiled in C
// translation units that cannot see the controller's headers.
//
// gm_failsafe_stop() masks every interrupt, drives each output to its off level through the GPIO registers, then records why
// it stopped in the RTC backup registers for the next boot to report (gm_postmortem.h, docs/fork/STM32-PORT.md section 11),
// and spins without feeding the watchdog. It does not return. The watchdog, if started, resets the chip.

#ifndef __ASSEMBLER__
#include <stdint.h>

// What stopped the controller, kept in gm_fault_reason for a debugger and in the post-mortem record. 1 to 6 are the codes the
// STM32duino FreeRTOS library blinks for the same faults.
#define GM_FAULT_ASSERT 1u         // a failed configASSERT
#define GM_FAULT_MALLOC 2u         // vApplicationMallocFailedHook: malloc or new found no memory
#define GM_FAULT_STACK_OVERFLOW 3u // vApplicationStackOverflowHook
#define GM_FAULT_HARD 4u           // HardFault: a fault that could not be taken through its own vector (interrupts disabled)
#define GM_FAULT_BUS 5u
#define GM_FAULT_USAGE 6u
#define GM_FAULT_MEMMANAGE 7u
#define GM_FAULT_NMI 8u
#define GM_FAULT_ERROR_HANDLER 9u  // the core's Error_Handler() or _Error_Handler(), e.g. a clock that does not start
#define GM_FAULT_EXIT 10u          // _exit(): abort(), assert(), std::terminate, a pure virtual call
#define GM_FAULT_TASK_STALL 11u    // the task watchdog found a stale mark; which task: gm_stalled_task (stm32_task_watchdog.cpp)
#define GM_FAULT_UNUSED_VECTOR 12u // an exception or interrupt that nothing in the build handles; which: IPSR in the record

#ifdef __cplusplus
extern "C" {
#endif
void gm_failsafe_stop(uint32_t reason) __attribute__((noreturn));
#ifdef __cplusplus
}
#endif
#endif // __ASSEMBLER__
