#pragma once
// SQ-02 bootloader: what boot_main.cpp (stage 1) and boot_update.cpp (stage 2) share. Both run from SRAM.
#include <gm_slots_logic.h>
#include <stdint.h>

namespace boot {

void watchdogReload();

// gm_slots::crc32Image() of `size` bytes of flash from `address`, with the CRC unit (its clock is on in the bootloader).
uint32_t flashCrc(uint32_t address, uint32_t size);

// STM32-PORT.md 13.6: wait for the module with the outputs off and take an update over J1. `states` are the slots as this
// boot found them. Never returns: it resets the chip once the module is done, has given up, or sent nothing for 30 s while a
// slot could start.
[[noreturn]] void runUpdate(const gm_slots::SlotState states[gm_slots::SLOT_COUNT]);

} // namespace boot
