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
// True if gm_postmortem_boot() found a valid record that no host had seen yet. A test-fault build faults only in a boot without
// one (fork/stm32/test_fault/gm_test_fault.h).
bool gm_postmortem_found_record();
