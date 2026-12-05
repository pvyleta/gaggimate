#pragma once
// STM32 spike: SensorLib is not built for the STM32 (it is in lib_ignore). The controller only uses the XL9555 I2C
// address range from this header, to probe for the gear pump add-on. No I/O expander class here.
#include <cstdint>

constexpr uint8_t XL9555_SLAVE_ADDRESS0 = 0x20;
constexpr uint8_t XL9555_SLAVE_ADDRESS1 = 0x21;
constexpr uint8_t XL9555_SLAVE_ADDRESS2 = 0x22;
constexpr uint8_t XL9555_SLAVE_ADDRESS3 = 0x23;
constexpr uint8_t XL9555_SLAVE_ADDRESS4 = 0x24;
constexpr uint8_t XL9555_SLAVE_ADDRESS5 = 0x25;
constexpr uint8_t XL9555_SLAVE_ADDRESS6 = 0x26;
constexpr uint8_t XL9555_SLAVE_ADDRESS7 = 0x27;
