#pragma once
// STM32 port: stands in for SensorLib's header, which the STM32 env leaves out (lib_ignore). GaggiMateController.cpp takes
// only the XL9555 I2C address constants from it, for the gear pump add-on probe, which the STM32 build compiles out. There is
// no I/O expander class here.
#include <cstdint>

constexpr uint8_t XL9555_SLAVE_ADDRESS0 = 0x20;
constexpr uint8_t XL9555_SLAVE_ADDRESS1 = 0x21;
constexpr uint8_t XL9555_SLAVE_ADDRESS2 = 0x22;
constexpr uint8_t XL9555_SLAVE_ADDRESS3 = 0x23;
constexpr uint8_t XL9555_SLAVE_ADDRESS4 = 0x24;
constexpr uint8_t XL9555_SLAVE_ADDRESS5 = 0x25;
constexpr uint8_t XL9555_SLAVE_ADDRESS6 = 0x26;
constexpr uint8_t XL9555_SLAVE_ADDRESS7 = 0x27;
