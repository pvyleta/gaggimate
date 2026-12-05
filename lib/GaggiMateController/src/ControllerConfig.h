#ifndef CONTROLLERCONFIG_H
#define CONTROLLERCONFIG_H
#include "peripherals/NtcTiming.h"
#include "peripherals/PressureTiming.h"
#include <array>
#include <string>

struct Capabilities {
    bool dimming = false;
    bool pressure = false;
    bool ssrPump = false;
    bool ledControls = false;
    bool tof = false;
    bool dualBoiler = false;
};

struct ControllerConfig {
    std::string name;

    // The autodetect value that is measured through a PCB voltage divider.
    // The detected value in milli volts is divided by 100 and rounded.
    uint16_t autodetectValue;

    uint8_t heaterPin;
    uint8_t altPin;
    uint8_t altOn;

    uint8_t pumpPin;
    uint8_t pumpSensePin = 0;
    uint8_t pumpOn;
    uint8_t valvePin;
    uint8_t valveOn;
    // Refill relay for solenoid / pump
    uint8_t refillPin = 0;
    // Auxiliary relay for solenoid / pump
    uint8_t auxPin = 0;

    uint8_t waterSensePin = 0;
    uint8_t tankLevelPin = 0;
    uint8_t ledPin = 0;
    uint8_t baristaLedPin = 0;

    uint8_t pressureScl = 0;
    uint8_t pressureSda = 0;

    uint8_t maxSckPin = 0;
    uint8_t maxCsPin = 0;
    uint8_t maxMisoPin = 0;

    uint8_t brewButtonPin;
    uint8_t steamButtonPin;
    uint8_t waterButtonPin = 0;

    uint8_t scaleClkPin;
    uint8_t scaleDat0Pin;
    uint8_t scaleDat1Pin;

    uint8_t sunriseSclPin;
    uint8_t sunriseSdaPin;

    uint8_t ext1Pin;
    uint8_t ext2Pin;
    uint8_t ext3Pin;
    uint8_t ext4Pin;
    uint8_t ext5Pin;

    Capabilities capabilites;
    // ADC channels 0..3 in SPS; zero disables the channel. Total <= 570.
    std::array<uint16_t, 4> adcRates = {0, 0, 0, 0};
    PressureControlRate pressureControlRate = PressureControlRate::Hz60;
    // Per ADS channel; only used where an NTC is instantiated.
    std::array<NtcTiming, 4> ntcTiming{};
};

const ControllerConfig GM_STANDARD_REV_1X = {.name = "GaggiMate Standard Rev 1.x",
                                             .autodetectValue = 0, // Voltage divider was missing in Rev 1.0 so it's 0
                                             .heaterPin = 14,
                                             .altPin = 11,
                                             .altOn = 1,
                                             .pumpPin = 9,
                                             .pumpOn = 1,
                                             .valvePin = 10,
                                             .valveOn = 1,
                                             .maxSckPin = 6,
                                             .maxCsPin = 7,
                                             .maxMisoPin = 4,
                                             .brewButtonPin = 38,
                                             .steamButtonPin = 48,
                                             .scaleClkPin = 17,
                                             .scaleDat0Pin = 18,
                                             .scaleDat1Pin = 39,
                                             .ext1Pin = 1,
                                             .ext2Pin = 2,
                                             .ext3Pin = 8,
                                             .ext4Pin = 12,
                                             .ext5Pin = 13,
                                             .capabilites = {},
                                             .adcRates = {0, 0, 0, 0}};

const ControllerConfig GM_STANDARD_REV_2X = {.name = "GaggiMate Standard Rev 2.x",
                                             .autodetectValue = 1,
                                             .heaterPin = 14,
                                             .altPin = 47,
                                             .altOn = 1,
                                             .pumpPin = 9,
                                             .pumpOn = 1,
                                             .valvePin = 10,
                                             .valveOn = 1,
                                             .maxSckPin = 6,
                                             .maxCsPin = 7,
                                             .maxMisoPin = 4,
                                             .brewButtonPin = 38,
                                             .steamButtonPin = 48,
                                             .scaleClkPin = 17,
                                             .scaleDat0Pin = 18,
                                             .scaleDat1Pin = 39,
                                             .sunriseSclPin = 44,
                                             .sunriseSdaPin = 43,
                                             .ext1Pin = 1,
                                             .ext2Pin = 2,
                                             .ext3Pin = 8,
                                             .ext4Pin = 12,
                                             .ext5Pin = 13,
                                             .capabilites =
                                                 {
                                                     .ssrPump = true,
                                                 },
                                             .adcRates = {0, 0, 0, 0}};

const ControllerConfig GM_PRO_REV_1x = {.name = "GaggiMate Pro Rev 1.0",
                                        .autodetectValue = 2,
                                        .heaterPin = 14,
                                        .altPin = 47,
                                        .altOn = 1,
                                        .pumpPin = 9,
                                        .pumpSensePin = 21,
                                        .pumpOn = 1,
                                        .valvePin = 10,
                                        .valveOn = 1,
                                        .pressureScl = 41,
                                        .pressureSda = 42,
                                        .maxSckPin = 6,
                                        .maxCsPin = 7,
                                        .maxMisoPin = 4,
                                        .brewButtonPin = 38,
                                        .steamButtonPin = 48,
                                        .scaleClkPin = 17,
                                        .scaleDat0Pin = 18,
                                        .scaleDat1Pin = 39,
                                        .sunriseSclPin = 44,
                                        .sunriseSdaPin = 43,
                                        .ext1Pin = 1,
                                        .ext2Pin = 2,
                                        .ext3Pin = 8,
                                        .ext4Pin = 12,
                                        .ext5Pin = 13,
                                        .capabilites =
                                            {
                                                .dimming = true,
                                                .pressure = true,
                                            },
                                        .adcRates = {500, 0, 0, 0},
                                        .pressureControlRate = PressureControlRate::Hz60};

const ControllerConfig GM_PRO_LEGO = {.name = "GaggiMate Pro Lego Build",
                                      .autodetectValue = 3,
                                      .heaterPin = 14,
                                      .altPin = 47,
                                      .altOn = 1,
                                      .pumpPin = 9,
                                      .pumpSensePin = 21,
                                      .pumpOn = 1,
                                      .valvePin = 10,
                                      .valveOn = 1,
                                      .pressureScl = 41,
                                      .pressureSda = 42,
                                      .maxSckPin = 6,
                                      .maxCsPin = 7,
                                      .maxMisoPin = 4,
                                      .brewButtonPin = 38,
                                      .steamButtonPin = 48,
                                      .scaleClkPin = 17,
                                      .scaleDat0Pin = 18,
                                      .scaleDat1Pin = 39,
                                      .sunriseSclPin = 44,
                                      .sunriseSdaPin = 43,
                                      .ext1Pin = 1,
                                      .ext2Pin = 2,
                                      .ext3Pin = 8,
                                      .ext4Pin = 12,
                                      .ext5Pin = 13,
                                      .capabilites =
                                          {
                                              .dimming = true,
                                              .pressure = true,
                                          },
                                      .adcRates = {500, 0, 0, 0},
                                      .pressureControlRate = PressureControlRate::Hz60};

const ControllerConfig GM_PRO_REV_11 = {.name = "GaggiMate Pro Rev 1.1",
                                        .autodetectValue = 4,
                                        .heaterPin = 14,
                                        .altPin = 47,
                                        .altOn = 1,
                                        .pumpPin = 9,
                                        .pumpSensePin = 21,
                                        .pumpOn = 1,
                                        .valvePin = 10,
                                        .valveOn = 1,
                                        .pressureScl = 41,
                                        .pressureSda = 42,
                                        .maxSckPin = 6,
                                        .maxCsPin = 7,
                                        .maxMisoPin = 4,
                                        .brewButtonPin = 38,
                                        .steamButtonPin = 48,
                                        .scaleClkPin = 17,
                                        .scaleDat0Pin = 18,
                                        .scaleDat1Pin = 39,
                                        .sunriseSclPin = 44,
                                        .sunriseSdaPin = 43,
                                        .ext1Pin = 1,
                                        .ext2Pin = 2,
                                        .ext3Pin = 8,
                                        .ext4Pin = 12,
                                        .ext5Pin = 13,
                                        .capabilites =
                                            {
                                                .dimming = true,
                                                .pressure = true,
                                            },
                                        .adcRates = {500, 0, 0, 0},
                                        .pressureControlRate = PressureControlRate::Hz60};

const ControllerConfig GM_STANDARD_REV_3X = {.name = "GaggiMate Standard Rev 3.x",
                                             .autodetectValue = 6,
                                             .heaterPin = 14,
                                             .altPin = 47,
                                             .altOn = 1,
                                             .pumpPin = 9,
                                             .pumpOn = 1,
                                             .valvePin = 10,
                                             .valveOn = 1,
                                             .maxSckPin = 6,
                                             .maxCsPin = 7,
                                             .maxMisoPin = 4,
                                             .brewButtonPin = 38,
                                             .steamButtonPin = 48,
                                             .scaleClkPin = 17,
                                             .scaleDat0Pin = 18,
                                             .scaleDat1Pin = 39,
                                             .sunriseSclPin = 44,
                                             .sunriseSdaPin = 43,
                                             .ext1Pin = 1,
                                             .ext2Pin = 2,
                                             .ext3Pin = 8,
                                             .ext4Pin = 12,
                                             .ext5Pin = 13,
                                             .capabilites =
                                                 {
                                                     .ssrPump = true,
                                                 },
                                             .adcRates = {0, 0, 0, 0}};

const ControllerConfig GM_MAX_REV10 = {.name = "GaggiMate Max Rev 1.x",
                                       .autodetectValue = 5,
                                       .heaterPin = 12,
                                       .altPin = 10,
                                       .altOn = 1,
                                       .pumpPin = 41,
                                       .pumpSensePin = 42,
                                       .pumpOn = 1,
                                       .valvePin = 13,
                                       .valveOn = 1,
                                       .refillPin = 21,
                                       .auxPin = 14,
                                       .waterSensePin = 38,
                                       .tankLevelPin = 17,
                                       .ledPin = 9,
                                       .baristaLedPin = 1,
                                       .pressureScl = 47,
                                       .pressureSda = 48,
                                       .brewButtonPin = 6,
                                       .steamButtonPin = 4,
                                       .waterButtonPin = 5,
                                       .scaleClkPin = 7,
                                       .scaleDat0Pin = 15,
                                       .scaleDat1Pin = 16,
                                       .sunriseSclPin = 8,
                                       .sunriseSdaPin = 18,
                                       .ext1Pin = 2,
                                       .ext2Pin = 47,
                                       .ext3Pin = 48,
                                       .ext4Pin = 44,
                                       .ext5Pin = 43,
                                       .capabilites =
                                           {
                                               .dimming = true,
                                               .pressure = true,
                                               .dualBoiler = true,
                                           },
                                       .adcRates = {500, 0, 35, 35},
                                       .pressureControlRate = PressureControlRate::Hz60,
                                       .ntcTiming = {{{}, {}, {100, 1120.355f}, {100, 1120.355f}}}};

#ifdef GAGGIUINO_V3
// Gaggiuino GaggiaBoard V3 with an ESP32-S3 adapter in the BlackPill socket.
// Not a GaggiMate PCB: it only exists when the controller is built with -DGAGGIUINO_V3, and then
// detectBoard() uses it directly with no autodetect. The guard matters: a namespace-scope const
// holding a std::string is constructed at boot even if unused, so an unguarded copy would change
// every stock binary.
// The GPIOs deliberately equal GM_PRO_REV_11, so the adapter reproduces that board's pin map.
// The comments name the BlackPill net each GPIO stands for. The pin map comes from the Eagle
// file and is not yet checked on the real board.
#ifdef GM_PLATFORM_STM32
// The same board with its own STM32F411 BlackPill in the socket (STM32 spike, env:controller-stm32-blackpill). Pins are
// STM32duino pin names for the BlackPill, from ADAPTER.md section 2 (the Eagle schematic, not yet checked on the board).
const ControllerConfig GAGGIUINO_V3_STM32 = {.name = "Gaggiuino PCB v3 (STM32F411 BlackPill)",
                                             .autodetectValue = 7, // unused, this build skips detection
                                             .heaterPin = PA15,    // J9 SSR1
                                             .altPin = PA8,        // J9 SSR2
                                             .altOn = 1,
                                             .pumpPin = PA1,       // optotriac and triac
                                             .pumpSensePin = PA0,  // zero-cross, EXTI0
                                             .pumpOn = 1,
                                             .valvePin = PC13, // valve SSR
                                             .valveOn = 1,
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
#else
const ControllerConfig GAGGIUINO_V3_ESP = {.name = "Gaggiuino PCB v3 (ESP32-S3 adapter)",
                                           .autodetectValue = 7, // unused, this build skips detection
                                           .heaterPin = 14,      // PA15, J9 SSR1
                                           .altPin = 47,         // PA8, J9 SSR2
                                           .altOn = 1,
                                           .pumpPin = 9,       // PA1, optotriac and triac
                                           .pumpSensePin = 21, // PA0, zero-cross
                                           .pumpOn = 1,
                                           .valvePin = 10, // PC13, valve SSR
                                           .valveOn = 1,
                                           .pressureScl = 41,    // PB6
                                           .pressureSda = 42,    // PB7
                                           .maxSckPin = 6,       // PA5
                                           .maxCsPin = 7,        // PA6
                                           .maxMisoPin = 4,      // PB4
                                           .brewButtonPin = 38,  // PC14
                                           .steamButtonPin = 48, // PC15
                                           .scaleClkPin = 17,    // PB0
                                           .scaleDat0Pin = 18,   // PB8
                                           .scaleDat1Pin = 39,   // PB9
                                           .sunriseSclPin = 0,   // disabled: GPIO43/44 carry the display UART below
                                           .sunriseSdaPin = 0,   // disabled
                                           .ext1Pin = 1,         // PA9, J27 UART1 TX: keep J27 empty (see ADAPTER.md)
                                           .ext2Pin = 2,         // PA10, J27 UART1 RX: keep J27 empty
                                           .ext3Pin = 8,         // PB15, J5 pin 2: keep J5 empty
                                           .ext4Pin = 44,        // PA3 via J1: UART RX from the display (U0RXD pad)
                                           .ext5Pin = 43,        // PA2 via J1: UART TX to the display (U0TXD pad)
                                           .capabilites =
                                               {
                                                   .dimming = true,
                                                   .pressure = true,
                                               },
                                           .adcRates = {500, 0, 0, 0}, // lower this if the I2C bus is marginal
                                           .pressureControlRate = PressureControlRate::Hz60};
#define GAGGIUINO_V3_CONFIG GAGGIUINO_V3_ESP
#endif // GM_PLATFORM_STM32
#endif // GAGGIUINO_V3

#endif // CONTROLLERCONFIG_H
