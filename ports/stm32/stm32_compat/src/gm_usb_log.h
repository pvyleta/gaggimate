#pragma once
// STM32 port, T-17: the one way anything in the controller writes to the USB CDC port. Used by gm_log (esp_compat.cpp), so by
// every ESP_LOGx, and by the bring-up diagnostics (src/controller/stm32_diag.cpp). Nothing here ever waits for the host; why that
// matters and how the room is judged: gm_usb_log_logic.h.
//
// For C++ translation units of env:controller-stm32-blackpill.
#include <stddef.h>
#include <stdint.h>

#include "gm_usb_log_logic.h"

// Queue `length` bytes for the port if a host has it open and the transmit queue has room for all of them, else do nothing.
// The room check and the write run with interrupts masked up to the kernel's ceiling (a few microseconds), so no other task can
// take the room in between and USBSerial::write() never reaches its spin loop. Callable from any task, from an interrupt at or
// below the kernel's ceiling (configMAX_SYSCALL_INTERRUPT_PRIORITY), and before the scheduler starts. Never from an interrupt
// above the ceiling: the mask does not hold one off, so it could take the room between the check and the write, and FreeRTOS
// allows such an interrupt no kernel call either. None calls it: above the ceiling run only the core's USB and UART handlers,
// which do not log, and the fault handlers, which record into the RTC backup registers. Returns Fits if the bytes were queued.
gm_usb_log::Verdict gm_usb_try_write(const uint8_t *data, size_t length);

// Lines gm_log dropped for lack of room since boot (not counting lines skipped because no host had the port open).
uint32_t gm_log_dropped();
