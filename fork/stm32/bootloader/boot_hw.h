#pragma once
// The bootloader's hardware helpers, shared by boot_main.cpp and boot_update.cpp. Both run from SRAM.
#include <gm_slots_logic.h>
#include <stdint.h>

namespace boot {

void watchdogReload();

// gm_slots::crc32Image() of `size` bytes of flash from `address`, with the CRC unit (its clock is on in the bootloader).
uint32_t flashCrc(uint32_t address, uint32_t size);

// firmware-update.md 7: wait for the module with the outputs off and take an update over J1. `states` are the slots as flash
// holds them, this boot's flag words included. Never returns: it resets the chip once the module is done, has given up, or sent
// nothing for 30 s while a slot could start.
[[noreturn]] void runUpdate(const gm_slots::SlotState states[gm_slots::SLOT_COUNT]);

} // namespace boot
