// Unit tests: hardware-verification decisions for the Gaggiuino PCB v3 build (BoardCheck.h).
// Host-side, no ESP32/Arduino runtime — pio test -e native -f fork/test_board_check.

#include <unity.h>

#include "BoardCheck.h"

using namespace board_check;

namespace {
// Builds a frame from decoded fields: thermocouple in 0.25 C steps, cold junction in 0.0625 C steps
// (12 bit two's complement), and the three fault bits. The fault bit D16 is set to match the fault bits.
uint32_t frame(int thermocoupleRaw, int coldJunctionRaw, uint32_t faultCode = 0) {
    const uint32_t tc = static_cast<uint32_t>(thermocoupleRaw) & 0x3FFFu;
    const uint32_t cj = static_cast<uint32_t>(coldJunctionRaw) & 0x0FFFu;
    return (tc << 18) | (faultCode != 0 ? MAX31855_FAULT_BIT : 0u) | (cj << 4) | (faultCode & MAX31855_FAULT_CODE_MASK);
}

constexpr int CJ_24_5_C = 392;    // 24.5 C / 0.0625
constexpr int CJ_MINUS_5_C = -80; // -5.0 C / 0.0625
constexpr int TC_93_C = 372;      // 93.0 C / 0.25
} // namespace

void setUp() { /* no shared fixture state */ }
void tearDown() { /* no shared fixture state */ }

// ---- one frame -----------------------------------------------------------------------------------------

void test_frame_normal_reading_is_valid() {
    TEST_ASSERT_TRUE(max31855FrameValid(frame(TC_93_C, CJ_24_5_C)));
    TEST_ASSERT_EQUAL_FLOAT(24.5f, max31855ColdJunctionC(frame(TC_93_C, CJ_24_5_C)));
}

void test_frame_negative_cold_junction_is_decoded() {
    const uint32_t f = frame(TC_93_C, CJ_MINUS_5_C);
    TEST_ASSERT_TRUE(max31855FrameValid(f));
    TEST_ASSERT_EQUAL_FLOAT(-5.0f, max31855ColdJunctionC(f));
}

void test_frame_with_thermocouple_fault_is_still_a_valid_chip() {
    // An unplugged or shorted thermocouple is the sensor's problem, not evidence of a wrong board.
    for (uint32_t code = 1; code <= 7; ++code)
        TEST_ASSERT_TRUE_MESSAGE(max31855FrameValid(frame(0, CJ_24_5_C, code)), "fault code frame");
}

void test_frame_all_zeros_is_rejected() { TEST_ASSERT_FALSE(max31855FrameValid(0x00000000u)); }

void test_frame_all_ones_is_rejected() { TEST_ASSERT_FALSE(max31855FrameValid(0xFFFFFFFFu)); }

void test_frame_with_reserved_bit_3_is_rejected() {
    TEST_ASSERT_FALSE(max31855FrameValid(frame(TC_93_C, CJ_24_5_C) | (1u << 3)));
}

void test_frame_with_reserved_bit_17_is_rejected() {
    TEST_ASSERT_FALSE(max31855FrameValid(frame(TC_93_C, CJ_24_5_C) | (1u << 17)));
}

void test_frame_fault_bit_without_fault_code_is_rejected() {
    TEST_ASSERT_FALSE(max31855FrameValid(frame(TC_93_C, CJ_24_5_C) | MAX31855_FAULT_BIT));
}

void test_frame_fault_code_without_fault_bit_is_rejected() {
    TEST_ASSERT_FALSE(max31855FrameValid(frame(TC_93_C, CJ_24_5_C) | 0x1u));
}

// ---- several frames ------------------------------------------------------------------------------------

void test_readings_steady_chip_is_plausible() {
    const uint32_t frames[3] = {frame(TC_93_C, CJ_24_5_C), frame(TC_93_C + 2, CJ_24_5_C), frame(TC_93_C + 3, CJ_24_5_C + 1)};
    TEST_ASSERT_TRUE(max31855ReadingsPlausible(frames, 3));
}

void test_readings_cold_junction_spread_over_limit_is_rejected() {
    // 20 counts = 1.25 C apart.
    const uint32_t frames[2] = {frame(TC_93_C, CJ_24_5_C), frame(TC_93_C, CJ_24_5_C + 20)};
    TEST_ASSERT_FALSE(max31855ReadingsPlausible(frames, 2));
}

void test_readings_cold_junction_spread_at_limit_is_accepted() {
    // 16 counts = exactly 1.0 C.
    const uint32_t frames[2] = {frame(TC_93_C, CJ_24_5_C), frame(TC_93_C, CJ_24_5_C + 16)};
    TEST_ASSERT_TRUE(max31855ReadingsPlausible(frames, 2));
}

void test_readings_one_bad_frame_rejects_all() {
    const uint32_t frames[3] = {frame(TC_93_C, CJ_24_5_C), 0xFFFFFFFFu, frame(TC_93_C, CJ_24_5_C)};
    TEST_ASSERT_FALSE(max31855ReadingsPlausible(frames, 3));
}

void test_readings_cold_junction_out_of_range_is_rejected() {
    const uint32_t cold[2] = {frame(0, -801), frame(0, -801)}; // -50.06 C
    TEST_ASSERT_FALSE(max31855ReadingsPlausible(cold, 2));
    const uint32_t hot[2] = {frame(0, 2047), frame(0, 2047)}; // 127.94 C, top of the 12-bit range, above the 125 C rating
    TEST_ASSERT_FALSE(max31855ReadingsPlausible(hot, 2));
}

void test_readings_empty_input_is_rejected() {
    const uint32_t one = frame(TC_93_C, CJ_24_5_C);
    TEST_ASSERT_FALSE(max31855ReadingsPlausible(&one, 0));
    TEST_ASSERT_FALSE(max31855ReadingsPlausible(nullptr, 3));
}

// ---- ADC chip ------------------------------------------------------------------------------------------

void test_adc_nominal_conversion_times() {
    TEST_ASSERT_EQUAL(static_cast<int>(AdcChip::Ads1015), static_cast<int>(classifyAdcConversion(7800)));
    TEST_ASSERT_EQUAL(static_cast<int>(AdcChip::Ads1115), static_cast<int>(classifyAdcConversion(125000)));
}

void test_adc_window_edges() {
    auto kind = [](uint32_t us) { return static_cast<int>(classifyAdcConversion(us)); };
    const int unknown = static_cast<int>(AdcChip::Unknown);
    const int ads1015 = static_cast<int>(AdcChip::Ads1015);
    const int ads1115 = static_cast<int>(AdcChip::Ads1115);
    TEST_ASSERT_EQUAL(unknown, kind(ADC_SLOWEST_ADS1015_MIN_US - 1));
    TEST_ASSERT_EQUAL(ads1015, kind(ADC_SLOWEST_ADS1015_MIN_US));
    TEST_ASSERT_EQUAL(ads1015, kind(ADC_SLOWEST_ADS1015_MAX_US));
    TEST_ASSERT_EQUAL(unknown, kind(ADC_SLOWEST_ADS1015_MAX_US + 1));
    TEST_ASSERT_EQUAL(unknown, kind(ADC_SLOWEST_ADS1115_MIN_US - 1));
    TEST_ASSERT_EQUAL(ads1115, kind(ADC_SLOWEST_ADS1115_MIN_US));
    TEST_ASSERT_EQUAL(ads1115, kind(ADC_SLOWEST_ADS1115_MAX_US));
    TEST_ASSERT_EQUAL(unknown, kind(ADC_SLOWEST_ADS1115_MAX_US + 1));
}

void test_adc_implausible_times_are_unknown() {
    TEST_ASSERT_EQUAL(static_cast<int>(AdcChip::Unknown), static_cast<int>(classifyAdcConversion(0)));
    // Between the two windows: neither chip converts that slowly or that quickly at code 0.
    TEST_ASSERT_EQUAL(static_cast<int>(AdcChip::Unknown), static_cast<int>(classifyAdcConversion(50000)));
    // A timeout (the chip never reported ready).
    TEST_ASSERT_EQUAL(static_cast<int>(AdcChip::Unknown), static_cast<int>(classifyAdcConversion(UINT32_MAX)));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_frame_normal_reading_is_valid);
    RUN_TEST(test_frame_negative_cold_junction_is_decoded);
    RUN_TEST(test_frame_with_thermocouple_fault_is_still_a_valid_chip);
    RUN_TEST(test_frame_all_zeros_is_rejected);
    RUN_TEST(test_frame_all_ones_is_rejected);
    RUN_TEST(test_frame_with_reserved_bit_3_is_rejected);
    RUN_TEST(test_frame_with_reserved_bit_17_is_rejected);
    RUN_TEST(test_frame_fault_bit_without_fault_code_is_rejected);
    RUN_TEST(test_frame_fault_code_without_fault_bit_is_rejected);
    RUN_TEST(test_readings_steady_chip_is_plausible);
    RUN_TEST(test_readings_cold_junction_spread_over_limit_is_rejected);
    RUN_TEST(test_readings_cold_junction_spread_at_limit_is_accepted);
    RUN_TEST(test_readings_one_bad_frame_rejects_all);
    RUN_TEST(test_readings_cold_junction_out_of_range_is_rejected);
    RUN_TEST(test_readings_empty_input_is_rejected);
    RUN_TEST(test_adc_nominal_conversion_times);
    RUN_TEST(test_adc_window_edges);
    RUN_TEST(test_adc_implausible_times_are_unknown);
    return UNITY_END();
}
