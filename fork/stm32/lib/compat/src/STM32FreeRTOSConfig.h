#pragma once
// STM32 port: the STM32duino FreeRTOS library reads this file, when it is on the include path, instead of its
// FreeRTOSConfig_Default.h. It takes the defaults and changes only how failures end, and adds what the faulttest envs need.
// The default file defines the three failure settings below without #ifndef guards, which is why this is a replacement that
// includes it and redefines them, rather than a STM32FreeRTOSConfig_extra.h.
#include "FreeRTOSConfig_Default.h"
#include "gm_failsafe.h"
#include "gm_fault_traps.h"

// The default masks interrupts and spins with every output at its last level.
#undef configASSERT
#define configASSERT(x)                                                                                                          \
    do {                                                                                                                         \
        if ((x) == 0)                                                                                                            \
            gm_failsafe_stop(GM_FAULT_ASSERT);                                                                                   \
    } while (0)

// The default is 0: no check, so an overflowing task stack would overwrite its neighbours unnoticed. Method 2 checks, at every
// switch away from a task, its stack pointer and the last 16 bytes of its stack, which are filled with a known value at
// creation (already done here because configUSE_TRACE_FACILITY is 1). A hit calls vApplicationStackOverflowHook
// (fork/stm32/lib/runtime/src/gm_failsafe.cpp).
#undef configCHECK_FOR_STACK_OVERFLOW
#define configCHECK_FOR_STACK_OVERFLOW 2

// That check runs only at a task switch, after the damage. The MPU guard of the running task's stack (gm_fault_traps.h)
// faults at the instruction that reaches it; the context switch moves it to the stack of the task that runs next. Expanded in
// FreeRTOS's tasks.c only, where pxCurrentTCB is the task just selected.
#define traceTASK_SWITCHED_IN() gm_stack_guard_switch_in((const void *)pxCurrentTCB->pxStack, pxCurrentTCB->pcTaskName)

// The heap is newlib's (heap_useNewlib_ST.c). With this set, its _sbrk_r calls vApplicationMallocFailedHook instead of
// letting malloc, new or a FreeRTOS create call return null, which the controller code does not check.
#undef configUSE_MALLOC_FAILED_HOOK
#define configUSE_MALLOC_FAILED_HOOK 1

// The faulttest envs only: they find a watched task to stop by its name (fork/stm32/test_fault/gm_test_fault.cpp). Without
// the flag the kernel is built as before.
#ifdef GM_STM32_TEST_FAULT
#undef INCLUDE_xTaskGetHandle
#define INCLUDE_xTaskGetHandle 1
#endif
