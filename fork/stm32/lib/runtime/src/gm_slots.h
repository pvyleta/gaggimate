#pragma once
// The controller's side of the bootloader (fork/docs/STM32-PORT.md 13.5 and 13.6), in the slot builds only (GM_STM32_SLOTS,
// env:controller-stm32-blackpill-a and -b). Implemented in gm_slots.cpp.
#ifdef GM_STM32_SLOTS
#include <stddef.h>
#include <stdint.h>

namespace gm_slots {
struct ImageInfo; // gm_slots_logic.h
}

// The image info block (fork/docs/STM32-PORT.md 13.3), 16 B aligned, found by the bootloader and fork/scripts/build/gm_slot_header.py by
// its magic. It carries the build's version stamp, which only the application's sources can see, so the application defines it
// (fork/stm32/src/stm32_image_info.cpp). gm_slots_poll() reads it, which keeps --gc-sections from dropping it.
extern "C" const gm_slots::ImageInfo gm_image_info;

// Called by the loop task after each controller.loop(). `ready` is GaggiMateController::slotConfirmReady(): idle, no error and
// a ping from the module within 5 s. Logs the slot's state once at the first call. Once 60 s have passed since boot and `ready`
// is true, confirms this image if its header is valid and not yet confirmed: one flash word, the only flash write the
// application makes (SQ-02 D2). A stale task watchdog mark resets the board long before that, so 60 s of calls means 60 s of
// health.
void gm_slots_poll(bool ready);

// The application's side of the update over J1, called by the OTA channel's receiver
// (lib/NanoPbComm/src/uart/UartOtaReceiverStm32.cpp) on the comms task.

// The INFO answer (UartOtaSlots.h) from both slot headers, each checked as the bootloader checks it. Returns its length.
size_t gm_slots_info(uint8_t *out, size_t cap);

// True if the machine is idle (pump power 0, valve closed, no heater setpoint, no autotune); every output is then switched off.
// Implemented in src/controller/main.cpp with GaggiMateController::slotEnterUpdate().
bool gm_slots_prepare_update();

// Leaves the application for the bootloader: interrupts masked, BKP17R "enter update", system reset. The bootloader drives the
// outputs off with its first instructions and answers the module's retransmitted request.
[[noreturn]] void gm_slots_enter_bootloader();

#endif
