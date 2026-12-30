#pragma once
// Gaggiuino PCB v3 (env:controller-stm32-blackpill): the four outputs that switch loads, each named once here.
// GAGGIUINO_V3_STM32 in ControllerConfig.h takes its pins from them, and the STM32 fail-safe
// (fork/stm32/lib/runtime/src/gm_failsafe.cpp) drives GAGGIUINO_V3_OUTPUTS to their off level in every fault path. The fail-safe
// cannot use the config object for that: it is built at run time in RAM, and a fault can come before it exists or after
// RAM is damaged. These are compile-time constants in flash.
//
// A header of its own because ControllerConfig.h defines config objects that every including file constructs at boot.
#ifndef GM_PLATFORM_STM32
#error "GaggiuinoV3Outputs.h is for the STM32 BlackPill build: use env:controller-stm32-blackpill"
#endif

#include <Arduino.h> // the pin names
#include <stdint.h>

struct GaggiuinoV3Output {
    uint8_t pin;     // STM32duino pin name, which is the V3 net name (gaggiuino-v3-board.md section 3.2)
    uint8_t onLevel; // the level that switches the load on; off is the other one
};

inline constexpr GaggiuinoV3Output GAGGIUINO_V3_HEATER = {PA15, 1}; // J9 SSR1
inline constexpr GaggiuinoV3Output GAGGIUINO_V3_ALT = {PA8, 1};     // J9 SSR2
inline constexpr GaggiuinoV3Output GAGGIUINO_V3_PUMP = {PA1, 1};    // optotriac and triac
inline constexpr GaggiuinoV3Output GAGGIUINO_V3_VALVE = {PC13, 1};  // valve SSR
inline constexpr GaggiuinoV3Output GAGGIUINO_V3_OUTPUTS[] = {GAGGIUINO_V3_HEATER, GAGGIUINO_V3_ALT, GAGGIUINO_V3_PUMP,
                                                             GAGGIUINO_V3_VALVE};

// ControllerConfig has no on level for these two: Heater::writeOutput and PSM (the dimmed pump) both switch on with HIGH.
static_assert(GAGGIUINO_V3_HEATER.onLevel == 1 && GAGGIUINO_V3_PUMP.onLevel == 1,
              "the heater and the dimmed pump switch on with HIGH, whatever this table says");
