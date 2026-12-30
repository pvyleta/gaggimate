#pragma once
// The bootloader's hardware helpers, shared by boot_main.cpp and boot_update.cpp, which run from SRAM, and by
// boot_start.cpp, which runs from flash and so may use only the constants and what is always inlined.
#include <gm_slots_logic.h>
#include <stdint.h>
#include <stm32f4xx.h>

namespace boot {

// ---- Flash (RM0383 3.5) --------------------------------------------------------------------------------------------------
inline constexpr uint32_t FLASH_UNLOCK_KEY1 = 0x45670123u;
inline constexpr uint32_t FLASH_UNLOCK_KEY2 = 0xCDEF89ABu;
inline constexpr uint32_t FLASH_ERRORS =
    FLASH_SR_OPERR | FLASH_SR_WRPERR | FLASH_SR_PGAERR | FLASH_SR_PGPERR | FLASH_SR_PGSERR | FLASH_SR_RDERR;

// Ready for an erase or a program: waits out a running one, clears what an earlier one left and unlocks the control register.
inline void unlockFlash() {
    while ((FLASH->SR & FLASH_SR_BSY) != 0u) {
    }
    FLASH->SR = FLASH_SR_EOP | FLASH_ERRORS; // write 1 to clear
    if ((FLASH->CR & FLASH_CR_LOCK) != 0u) {
        FLASH->KEYR = FLASH_UNLOCK_KEY1;
        FLASH->KEYR = FLASH_UNLOCK_KEY2;
    }
}

// ---- Independent watchdog (RM0383 15.4) -----------------------------------------------------------------------------------
inline constexpr uint32_t IWDG_KEY_START = 0xCCCCu;
inline constexpr uint32_t IWDG_KEY_UNLOCK = 0x5555u;
inline constexpr uint32_t IWDG_KEY_RELOAD = 0xAAAAu;

// A new time for the running watchdog, in the HAL's order: unlock, set, wait for the update, reload. Always inlined, because
// Reset_Handler calls it before the code has been copied to SRAM (boot_start.cpp), where an out-of-line function would be.
__attribute__((always_inline)) inline void setWatchdog(uint32_t prescaler, uint32_t reload) {
    IWDG->KR = IWDG_KEY_UNLOCK;
    IWDG->PR = prescaler;
    IWDG->RLR = reload;
    for (uint32_t i = 0; (IWDG->SR & (IWDG_SR_PVU | IWDG_SR_RVU)) != 0u && i < 200000u; ++i) {
    }
    IWDG->KR = IWDG_KEY_RELOAD;
}

void watchdogReload();

// gm_slots::crc32Image() of `size` bytes of flash from `address`, with the CRC unit (its clock is on in the bootloader).
uint32_t flashCrc(uint32_t address, uint32_t size);

// firmware-update.md 7: wait for the module with the outputs off and take an update over J1. `states` are the slots as flash
// holds them, this boot's flag words included. Never returns: it resets the chip once the module is done, has given up, or sent
// nothing for 30 s while a slot could start.
[[noreturn]] void runUpdate(const gm_slots::SlotState states[gm_slots::SLOT_COUNT]);

} // namespace boot
