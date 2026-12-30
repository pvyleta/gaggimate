// The MAX31855 temperature filter as the STM32 build runs it: pure, so a host test can check it
// (test/fork/test_thermocouple_filter). Used only under GM_PLATFORM_STM32; the ESP32 builds keep upstream's inline filter.
#ifndef THERMOCOUPLEFILTER_H
#define THERMOCOUPLEFILTER_H

namespace thermocouple_filter {

// Upstream's weights: each valid sample (every 250 ms) moves the filtered value a fifth of the way to it.
constexpr float kSampleWeight = 0.2f;
constexpr float kFilteredWeight = 0.8f;

// One filter step for a valid sample (above 0 C). Upstream starts the filtered value at 0 and averages the first sample into
// it, so after a boot with a hot boiler the reading climbs from 0 and stays more than 5 C low for about 3 s (13 samples at
// 93 C), long enough for the heater to run at full power against a boiler that is already hot. Here the first valid sample
// is taken as it is, and the filter runs from there. `seeded` is the caller's flag, false until that first sample.
inline float step(float filtered, float sample, bool &seeded) {
    if (!seeded) {
        seeded = true;
        return sample;
    }
    return kSampleWeight * sample + kFilteredWeight * filtered;
}

} // namespace thermocouple_filter

#endif // THERMOCOUPLEFILTER_H
