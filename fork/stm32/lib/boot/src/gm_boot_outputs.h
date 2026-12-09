#pragma once
// The four outputs the bootloader drives off with its first instructions (fork/docs/STM32-PORT.md 13.7), as GPIO port and pin,
// because the bootloader has no Arduino pin names. The same list as GAGGIUINO_V3_OUTPUTS in GaggiuinoV3Outputs.h; the host test
// test/fork/test_slots_logic keeps the two equal. Pure, no device headers.
#include <stdint.h>

namespace gm_boot_outputs {

inline constexpr uint8_t PORT_A = 0;
inline constexpr uint8_t PORT_C = 2;

struct Pin {
    uint8_t port;    // PORT_A, PORT_C
    uint8_t pin;     // 0 to 15
    uint8_t onLevel; // the level that switches the load on; the bootloader drives the other one
};

inline constexpr Pin PINS[] = {
    {PORT_A, 15, 1}, // heater, J9 SSR1
    {PORT_A, 8, 1},  // SSR2
    {PORT_A, 1, 1},  // pump
    {PORT_C, 13, 1}, // valve
};
inline constexpr uint8_t COUNT = sizeof(PINS) / sizeof(PINS[0]);

// Bit masks per port, computed at compile time so that the start-up code (fork/stm32/bootloader/boot_start.cpp) reads no table
// from SRAM: it runs before the bootloader's code and constants have been copied there.
inline constexpr uint16_t mask(uint8_t port) {
    uint16_t m = 0;
    for (const Pin &p : PINS)
        if (p.port == port)
            m |= static_cast<uint16_t>(1u << p.pin);
    return m;
}
inline constexpr uint16_t offHighMask(uint8_t port) {
    uint16_t m = 0;
    for (const Pin &p : PINS)
        if (p.port == port && p.onLevel == 0)
            m |= static_cast<uint16_t>(1u << p.pin);
    return m;
}
// GPIOx_MODER and GPIOx_PUPDR use two bits per pin.
inline constexpr uint32_t twoBitMask(uint16_t pins) {
    uint32_t m = 0;
    for (uint8_t pin = 0; pin < 16; ++pin)
        if (pins & (1u << pin))
            m |= 3u << (2 * pin);
    return m;
}
inline constexpr uint32_t outputMode(uint16_t pins) { // MODER 01: general-purpose output
    uint32_t m = 0;
    for (uint8_t pin = 0; pin < 16; ++pin)
        if (pins & (1u << pin))
            m |= 1u << (2 * pin);
    return m;
}

// PA13 and PA14 are SWD: the bootloader must never take them.
static_assert((mask(PORT_A) & ((1u << 13) | (1u << 14))) == 0, "an output on the SWD pins would lock out the ST-Link");

} // namespace gm_boot_outputs
