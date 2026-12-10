#pragma once
// Why the controller last stopped, kept across the reset, and why the chip last reset. Implemented in
// gm_postmortem.cpp; the pure rules and the report format are in gm_postmortem_logic.h, what the report lines
// mean in faults-and-watchdog.md 5.
// - The fail-safe stop (gm_failsafe.cpp), after it has driven the outputs off, calls gm_postmortem_record(): a few register
//   writes into the RTC backup registers, with no heap, no kernel and interrupts masked.
// - setup() calls gm_postmortem_boot() first: it reads and clears the RCC reset flags, takes a copy of the record and counts
//   this boot in it (or clears it, if a host saw it in an earlier boot, or if it is not valid).
// - gm_postmortem_start() creates a low-priority task that sends the report (reset cause, last stop) each time a terminal
//   opens the USB port, and marks the record seen once it is queued. It is not one of the tasks the task watchdog checks, so
//   waiting for a host never trips it.
// For C++ translation units of env:controller-stm32-blackpill only; callers guard it with GM_PLATFORM_STM32.
#include <stdint.h>

#include "gm_postmortem_logic.h"

void gm_postmortem_record(const gm_postmortem::Stop &stop);
void gm_postmortem_boot();
void gm_postmortem_start();

#ifdef GM_STM32_TEST_FAULT
// Test builds only: build with -DGM_STM32_TEST_FAULT=1 (a bus error), =2 (the loop task stops marking itself alive), =3
// (a null-pointer read), =4 (a 32-bit division by zero), =5 (the loop task's stack overflows into its guard), =6 (a
// call into RAM), =7 (the main stack overflows into its guard), =8 (a 64-bit division by zero) or =9 (the brew switch's
// task stops marking itself alive); what each must leave in the record: faults-and-watchdog.md 9.3. Called by the loop
// task after each pass; GM_STM32_TEST_FAULT_DELAY_MS (20 s) after boot, and only in a boot that found no post-mortem
// record (unless GM_STM32_TEST_FAULT_EVERY_BOOT), it faults. Without the flag neither this nor its call exists.
void gm_test_fault_poll();
#endif
