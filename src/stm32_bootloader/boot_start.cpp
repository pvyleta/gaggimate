// The bootloader's first instructions after a reset (docs/fork/STM32-PORT.md 13.4 and 13.7). They run from flash, before the
// copy to SRAM, so they may call nothing outside the .boot section and read nothing from SRAM. Every helper is always-inline,
// and every value comes from a constexpr in gm_boot_outputs.h, so the compiler puts it in an immediate or the .boot literal
// pool. After a change, check the disassembly (13.15): no load from 0x2000xxxx before the copy loop.
#include <gm_boot_outputs.h>
#include <stdint.h>
#include <stm32f4xx.h>

extern "C" {
extern uint32_t _sram_load, _sram_copy, _eram_copy, _sbss, _ebss;
// In SRAM, more than 16 MB away from this code, so a plain branch cannot reach it.
void bootloader_main() __attribute__((long_call, noreturn));
void Reset_Handler() __attribute__((noreturn));
void Fault_Handler() __attribute__((noreturn));
}

namespace {

namespace out = gm_boot_outputs;

constexpr bool onlyPortsAC() {
    for (const out::Pin &p : out::PINS)
        if (p.port != out::PORT_A && p.port != out::PORT_C)
            return false;
    return true;
}
static_assert(onlyPortsAC(), "an output on a port other than A or C: add its clock and its outputsOff() call");

// Drive `Pins` of one port to their off level as push-pull outputs. The output latch is set first, so a pin takes its off
// level the moment it becomes an output.
template <uint32_t Base, uint16_t Pins, uint16_t OffHigh> __attribute__((always_inline)) inline void outputsOff() {
    GPIO_TypeDef *const gpio = reinterpret_cast<GPIO_TypeDef *>(Base);
    constexpr uint32_t bsrr = (static_cast<uint32_t>(Pins & ~OffHigh) << 16) | OffHigh;
    constexpr uint32_t pins2 = out::twoBitMask(Pins);
    constexpr uint32_t mode = out::outputMode(Pins);
    gpio->BSRR = bsrr;
    gpio->OTYPER &= ~static_cast<uint32_t>(Pins); // push-pull
    gpio->PUPDR &= ~pins2;                        // no pull: PA15 (JTDI) comes out of reset with a pull-up
    gpio->MODER = (gpio->MODER & ~pins2) | mode;  // general-purpose output
}

} // namespace

extern "C" __attribute__((section(".boot"), used)) void Reset_Handler() {
    // 1. The heater, SSR2, pump and valve off (13.7). Until here they float.
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOCEN;
    (void)RCC->AHB1ENR; // the clocks take effect two cycles after the write
    outputsOff<GPIOA_BASE, out::mask(out::PORT_A), out::offHighMask(out::PORT_A)>();
    outputsOff<GPIOC_BASE, out::mask(out::PORT_C), out::offHighMask(out::PORT_C)>();

    // 2. The watchdog, whether or not the reset left it running: prescaler 256, reload 1000, about 8 s (5.4 s with the
    // fastest LSI, 15 s with the slowest). The same order as the HAL: start, unlock, set, wait for the update, reload.
    IWDG->KR = 0xCCCCu;
    IWDG->KR = 0x5555u;
    IWDG->PR = 6u;
    IWDG->RLR = 1000u;
    for (uint32_t i = 0; (IWDG->SR & (IWDG_SR_PVU | IWDG_SR_RVU)) != 0u && i < 200000u; ++i) {
    }
    IWDG->KR = 0xAAAAu;

    // 3. Code, constants and data to SRAM, .bss to zero. Volatile stores, so the compiler cannot turn the loops into calls.
    // The linker script (bootloader.ld) places each pair of symbols in one region, but C++ sees separate objects.
    const uint32_t *src = &_sram_load;
    // cppcheck-suppress comparePointers
    for (uint32_t *dst = &_sram_copy; dst < &_eram_copy; ++dst, ++src)
        *reinterpret_cast<volatile uint32_t *>(dst) = *src;
    // cppcheck-suppress comparePointers
    for (uint32_t *dst = &_sbss; dst < &_ebss; ++dst)
        *reinterpret_cast<volatile uint32_t *>(dst) = 0u;

    bootloader_main();
}

// Any fault: spin with the outputs off until the watchdog resets the chip. The mode word then says the bootloader was running,
// so the reset does not count against a slot (13.8).
extern "C" __attribute__((section(".boot"), used)) void Fault_Handler() {
    for (;;) {
    }
}
