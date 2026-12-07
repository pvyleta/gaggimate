#pragma once
// SQ-02 (STM32-PORT.md 13.5): the controller's side of the bootloader, in the slot builds only (GM_STM32_SLOTS,
// env:controller-stm32-blackpill-a and -b). Implemented in src/controller/stm32_slots.cpp.
#ifdef GM_STM32_SLOTS

// Called by the loop task after each controller.loop(). `ready` is GaggiMateController::slotConfirmReady(): idle, no error and
// a ping from the module within 5 s. Logs the slot's state once at the first call. Once 60 s have passed since boot and `ready`
// is true, confirms this image if its header is valid and not yet confirmed: one flash word, the only flash write the
// application makes (D2). A stale task watchdog mark resets the board long before that, so 60 s of calls means 60 s of health.
void gm_slots_poll(bool ready);

#endif
