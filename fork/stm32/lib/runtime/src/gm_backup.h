#pragma once
// STM32 port: write access to the backup domain, where the RTC backup registers live (the post-mortem record and the
// bootloader's mode word). Register accesses only, so the fail-safe stop may call it.
#include <Arduino.h>

inline void gm_backup_unlock() {
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    (void)RCC->APB1ENR; // the clock takes effect two cycles after the write
    PWR->CR |= PWR_CR_DBP;
    (void)PWR->CR;
}

inline void gm_backup_lock() { PWR->CR &= ~PWR_CR_DBP; }
