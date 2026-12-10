#ifndef BOARD_CHECK_H
#define BOARD_CHECK_H

#include <cstddef>
#include <cstdint>

// Decisions for verifying that the hardware matches a board config. This file has no Arduino or ESP
// includes so it can be unit-tested on the host (test/fork/test_board_check). Bus access lives in
// GaggiuinoV3Check.cpp.
//
// A board cannot be identified by software alone unless it carries an ID. These checks instead confirm that
// the peripherals the config expects answer on the pins the config names, in a way a different board or a
// bare module would not.
namespace board_check {

// ---- MAX31855 thermocouple amplifier ---------------------------------------------------------------------
// 32-bit frame, MSB first (MAX31855 datasheet, "SPI Interface"):
//   D31..D18 thermocouple temperature, D17 reserved (always 0), D16 fault,
//   D15..D4 cold junction temperature (12 bit signed, 0.0625 C), D3 reserved (always 0),
//   D2 short to VCC, D1 short to GND, D0 open circuit.
// D16 is 1 exactly when at least one of D2..D0 is 1.
constexpr uint32_t MAX31855_RESERVED_MASK = (1u << 17) | (1u << 3);
constexpr uint32_t MAX31855_FAULT_BIT = 1u << 16;
constexpr uint32_t MAX31855_FAULT_CODE_MASK = 0x7u;

// Cold junction range the chip is rated for; the spread limit rejects a bus that returns changing noise.
constexpr float MAX31855_COLD_JUNCTION_MIN_C = -40.0f;
constexpr float MAX31855_COLD_JUNCTION_MAX_C = 125.0f;
constexpr float MAX31855_COLD_JUNCTION_MAX_SPREAD_C = 1.0f;

// Structure of one frame. An open or shorted thermocouple is still a valid frame: this checks the chip,
// not the sensor wired to it. All zeros (MISO stuck low) and all ones (stuck high or no pull-up) are rejected.
constexpr bool max31855FrameValid(uint32_t frame) {
    if (frame == 0u || frame == 0xFFFFFFFFu)
        return false;
    if ((frame & MAX31855_RESERVED_MASK) != 0u)
        return false;
    const bool faultBit = (frame & MAX31855_FAULT_BIT) != 0u;
    const bool faultCode = (frame & MAX31855_FAULT_CODE_MASK) != 0u;
    return faultBit == faultCode;
}

constexpr float max31855ColdJunctionC(uint32_t frame) {
    int32_t raw = static_cast<int32_t>((frame >> 4) & 0x0FFFu);
    if ((raw & 0x0800) != 0)
        raw -= 0x1000;
    return static_cast<float>(raw) * 0.0625f;
}

// Several frames read apart by more than one conversion time. Every frame must be well formed, and the cold
// junction (the chip's own temperature) must be in range and steady, which random bus noise is not.
inline bool max31855ReadingsPlausible(const uint32_t *frames, size_t count) {
    if (frames == nullptr || count == 0)
        return false;
    float lowest = 0.0f;
    float highest = 0.0f;
    for (size_t i = 0; i < count; ++i) {
        if (!max31855FrameValid(frames[i]))
            return false;
        const float temperature = max31855ColdJunctionC(frames[i]);
        if (temperature < MAX31855_COLD_JUNCTION_MIN_C || temperature > MAX31855_COLD_JUNCTION_MAX_C)
            return false;
        if (i == 0 || temperature < lowest)
            lowest = temperature;
        if (i == 0 || temperature > highest)
            highest = temperature;
    }
    return highest - lowest <= MAX31855_COLD_JUNCTION_MAX_SPREAD_C;
}

// ---- ADS1015 / ADS1115 -------------------------------------------------------------------------------------
// Both chips answer at the same address and share registers, so an address probe cannot tell them apart.
// Their conversion time at data-rate code 0 differs by a factor of 16 (datasheets): the ADS1015 runs at
// 128 SPS (about 7.8 ms) and the ADS1115 at 8 SPS (about 125 ms). The windows leave room for the data-rate
// tolerance and for the polling granularity of the I2C reads.
enum class AdcChip : uint8_t { Unknown, Ads1015, Ads1115 };

constexpr uint32_t ADC_SLOWEST_ADS1015_MIN_US = 4000;
constexpr uint32_t ADC_SLOWEST_ADS1015_MAX_US = 30000;
constexpr uint32_t ADC_SLOWEST_ADS1115_MIN_US = 90000;
constexpr uint32_t ADC_SLOWEST_ADS1115_MAX_US = 250000;

// Time from starting a single-shot conversion at data-rate code 0 until the chip reports it done.
constexpr AdcChip classifyAdcConversion(uint32_t elapsedUs) {
    if (elapsedUs >= ADC_SLOWEST_ADS1015_MIN_US && elapsedUs <= ADC_SLOWEST_ADS1015_MAX_US)
        return AdcChip::Ads1015;
    if (elapsedUs >= ADC_SLOWEST_ADS1115_MIN_US && elapsedUs <= ADC_SLOWEST_ADS1115_MAX_US)
        return AdcChip::Ads1115;
    return AdcChip::Unknown;
}

} // namespace board_check

#endif // BOARD_CHECK_H
