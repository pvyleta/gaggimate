#pragma once
// STM32 port: the STM32duino core includes this file, when it is on the include path, from its HAL configuration, which
// every core, HAL and variant source reads before stm32_def.h defines Error_Handler(). Only the error handler is set here.
//
// The PlatformIO build defines NDEBUG, so the core's Error_Handler() and _Error_Handler() are macros that loop forever in
// place, with the outputs at their last level (stm32_def.h). The variant calls Error_Handler() when the clocks fail to
// start, which is before setup() has driven any output. stm32_def.h only defines its loops if these are not defined yet:
// that guard and this file are the core's way to replace them, so defining them here sends every call to the fail-safe stop.

#ifndef NDEBUG
// Without NDEBUG the core declares _Error_Handler() as a weak function, which these macros would break. Fail the build
// rather than leave that path without the fail-safe.
#error "hal_conf_extra.h expects NDEBUG (set by the PlatformIO STM32 builder); see fork/stm32/lib/runtime/src/gm_failsafe.cpp"
#endif

#include "gm_failsafe.h"

#ifndef __ASSEMBLER__
#define _Error_Handler(str, value)                                                                                               \
    do {                                                                                                                         \
        (void)(str);                                                                                                             \
        (void)(value);                                                                                                           \
        gm_failsafe_stop(GM_FAULT_ERROR_HANDLER);                                                                                \
    } while (0)
#define Error_Handler() gm_failsafe_stop(GM_FAULT_ERROR_HANDLER)
#endif
