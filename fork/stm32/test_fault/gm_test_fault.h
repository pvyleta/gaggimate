#pragma once
// STM32 port: faults on purpose, for the bench and the BlackPill sim (faults-and-watchdog.md 9.3). Only the faulttest envs
// (controller-stm32-blackpill-faulttest and its slot A variant) build gm_test_fault.cpp and set GM_STM32_TEST_FAULT; no daily
// image has this code or its call. A daily env given -DGM_STM32_TEST_FAULT does not link: gm_test_fault_poll() is missing.
//
// Build flags, all optional, passed for one build through PLATFORMIO_BUILD_FLAGS:
// - GM_STM32_TEST_FAULT_KIND: which fault, 1 to 9 (default 3); what each must leave in the record: faults-and-watchdog.md
//   9.3. The sim's tests rewrite gm_test_fault_kind in RAM instead, so that one image covers every kind.
// - GM_STM32_TEST_FAULT_DELAY_MS: how long after boot (default 20 s).
// - GM_STM32_TEST_FAULT_EVERY_BOOT: fault at every boot; otherwise only in a boot that found no post-mortem record.
#ifndef GM_STM32_TEST_FAULT
#error "gm_test_fault.h is for the faulttest envs only (fork/platformio.ini)"
#endif

// Called by the loop task after each pass (GmControllerHooks::loopPass). Logs once what it will do, and faults once the time
// has come.
void gm_test_fault_poll();
