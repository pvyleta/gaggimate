// Gaggiuino GaggiaBoard V3 with its own STM32F411 BlackPill in the socket (env:controller-stm32-blackpill,
// stm32-port.md). Not a GaggiMate PCB: it only exists when the controller is built with -DGAGGIUINO_V3, and
// detectBoard() then uses it directly with no autodetect. Included at the end of upstream's ControllerConfig.h, after
// struct ControllerConfig, and only under GAGGIUINO_V3: a namespace-scope const holding a std::string is constructed at boot
// even if unused, so an unguarded copy would change every stock binary.
// Pins are STM32duino pin names, which are the V3 net names. They come from the Eagle schematic and agree with the legacy
// Gaggiuino pindef.h (gaggiuino-v3-board.md sections 3.2 and 8, L-040).
#ifndef GAGGIUINOV3BOARD_H
#define GAGGIUINOV3BOARD_H

#ifndef GM_PLATFORM_STM32
#error "GAGGIUINO_V3 is the STM32 BlackPill build: use env:controller-stm32-blackpill"
#endif

#include "GaggiuinoV3Outputs.h" // heater, SSR2, pump and valve pins, shared with the STM32 fail-safe

const ControllerConfig GAGGIUINO_V3_STM32 = {.name = "Gaggiuino PCB v3 (STM32F411 BlackPill)",
                                             .autodetectValue = 7, // unused, this build skips detection
                                             .heaterPin = GAGGIUINO_V3_HEATER.pin,
                                             .altPin = GAGGIUINO_V3_ALT.pin,
                                             .altOn = GAGGIUINO_V3_ALT.onLevel,
                                             .pumpPin = GAGGIUINO_V3_PUMP.pin,
                                             .pumpSensePin = PA0, // zero-cross, EXTI0
                                             .pumpOn = GAGGIUINO_V3_PUMP.onLevel,
                                             .valvePin = GAGGIUINO_V3_VALVE.pin,
                                             .valveOn = GAGGIUINO_V3_VALVE.onLevel,
                                             .pressureScl = PB6, // I2C1
                                             .pressureSda = PB7,
                                             .maxSckPin = PA5,
                                             .maxCsPin = PA6,
                                             .maxMisoPin = PB4,
                                             .brewButtonPin = PC14,
                                             .steamButtonPin = PC15,
                                             .scaleClkPin = PB0,
                                             .scaleDat0Pin = PB8,
                                             .scaleDat1Pin = PB9,
                                             .sunriseSclPin = 0,
                                             .sunriseSdaPin = 0,
                                             .ext1Pin = 0, // J27 / J5 add-on probing is compiled out on the STM32
                                             .ext2Pin = 0,
                                             .ext3Pin = 0,
                                             .ext4Pin = PA3, // USART2 RX from the display (J1)
                                             .ext5Pin = PA2, // USART2 TX to the display (J1)
                                             .capabilites =
                                                 {
                                                     .dimming = true,
                                                     .pressure = true,
                                                 },
                                             .adcRates = {500, 0, 0, 0},
                                             .pressureControlRate = PressureControlRate::Hz60};
#define GAGGIUINO_V3_CONFIG GAGGIUINO_V3_STM32

#endif // GAGGIUINOV3BOARD_H
