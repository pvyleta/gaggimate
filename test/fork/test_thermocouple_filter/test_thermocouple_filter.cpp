// Unit tests: the STM32 build's thermocouple filter (lib/GaggiMateController/src/peripherals/ThermocoupleFilter.h). The first
// valid sample seeds the filter, so a reset with a hot boiler reads the boiler's temperature at once instead of climbing from 0.
// Host-side, no FreeRTOS or Arduino runtime: pio test -e native -f fork/test_thermocouple_filter.

#include <unity.h>

#include <stdint.h>
#include <string.h>

#include "../../../lib/GaggiMateController/src/peripherals/ThermocoupleFilter.h"

using thermocouple_filter::step;

static uint32_t bitsOf(float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

void setUp() {}
void tearDown() {}

void test_first_valid_sample_is_taken_as_it_is() {
    bool seeded = false;
    TEST_ASSERT_EQUAL_FLOAT(93.0f, step(0.0f, 93.0f, seeded));
    TEST_ASSERT_TRUE(seeded);
}

void test_after_the_seed_each_sample_moves_a_fifth_of_the_way() {
    bool seeded = true;
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 91.0f, step(90.0f, 95.0f, seeded)); // 0.2 * 95 + 0.8 * 90
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 89.0f, step(90.0f, 85.0f, seeded));
    TEST_ASSERT_TRUE(seeded);
}

void test_the_seed_happens_once() {
    bool seeded = false;
    float filtered = step(0.0f, 93.0f, seeded);
    filtered = step(filtered, 98.0f, seeded); // a later sample is filtered, not taken
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 94.0f, filtered);
}

void test_filtered_values_match_upstream_bit_for_bit_after_the_seed() {
    // Upstream's line is `temperature = 0.2f * temp + 0.8f * temperature;`: same operands, same order, same float result.
    bool seeded = true;
    const float samples[] = {93.0f, 92.75f, 93.25f, 120.5f, 21.0f};
    float ours = 50.0f;
    float upstream = 50.0f;
    for (float sample : samples) {
        ours = step(ours, sample, seeded);
        upstream = 0.2f * sample + 0.8f * upstream;
        TEST_ASSERT_EQUAL_UINT32(bitsOf(upstream), bitsOf(ours));
    }
}

void test_hot_boot_reads_true_at_once_where_upstream_lags_three_seconds() {
    const float boiler = 93.0f;
    bool seeded = false;
    TEST_ASSERT_EQUAL_FLOAT(boiler, step(0.0f, boiler, seeded));

    // Upstream: the filter starts at 0 and is averaged from the first sample (as if already seeded). A sample every 250 ms.
    bool upstreamSeeded = true;
    float upstream = 0.0f;
    for (int n = 1; n <= 13; ++n)
        upstream = step(upstream, boiler, upstreamSeeded);
    TEST_ASSERT_TRUE(boiler - upstream > 5.0f); // 13 samples, 3 s from the first: still more than 5 C low
    upstream = step(upstream, boiler, upstreamSeeded);
    TEST_ASSERT_TRUE(boiler - upstream < 5.0f); // the 14th sample brings it within 5 C
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_first_valid_sample_is_taken_as_it_is);
    RUN_TEST(test_after_the_seed_each_sample_moves_a_fifth_of_the_way);
    RUN_TEST(test_the_seed_happens_once);
    RUN_TEST(test_filtered_values_match_upstream_bit_for_bit_after_the_seed);
    RUN_TEST(test_hot_boot_reads_true_at_once_where_upstream_lags_three_seconds);
    return UNITY_END();
}
