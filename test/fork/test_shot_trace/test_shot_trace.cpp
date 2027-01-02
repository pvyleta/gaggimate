#include <ShotTrace.h>
#include <cmath>
#include <unity.h>

using namespace shot_trace;

void setUp() {}
void tearDown() {}

static Sample at(uint32_t t, float weight = 0.0f, float pressure = 0.0f) { return {t, pressure, 0.0f, weight, 93.0f}; }

void test_samples_closer_than_the_spacing_only_update_the_weight() {
    Trace trace;
    trace.start();
    trace.add(at(0, 0.0f));
    trace.add(at(100, 1.5f));
    trace.add(at(250, 2.0f));
    TEST_ASSERT_EQUAL(2, trace.samples().size());
    TEST_ASSERT_EQUAL_FLOAT(1.5f, trace.samples()[0].weight);
}

void test_a_long_shot_halves_the_list_and_doubles_the_spacing() {
    Trace trace;
    trace.start();
    for (uint32_t i = 0; i < kMaxSamples; i++)
        trace.add(at(i * kFirstSpacingMs));
    TEST_ASSERT_EQUAL(kMaxSamples, trace.samples().size());
    trace.add(at(kMaxSamples * kFirstSpacingMs));
    TEST_ASSERT_EQUAL(kMaxSamples / 2 + 1, trace.samples().size());
    TEST_ASSERT_EQUAL(2 * kFirstSpacingMs, trace.spacingMs());
    TEST_ASSERT_EQUAL_UINT32(2 * kFirstSpacingMs, trace.samples()[1].tMs);
    for (uint32_t t = 0; t < 600000; t += 100)
        trace.add(at(t + kMaxSamples * kFirstSpacingMs + 1));
    TEST_ASSERT_TRUE(trace.samples().size() <= kMaxSamples);
}

void test_peak_pressure_counts_every_reading() {
    Trace trace;
    trace.start();
    trace.add(at(0, 0.0f, 2.0f));
    trace.add(at(10, 0.0f, 9.4f)); // dropped as a sample, still the peak
    trace.add(at(300, 0.0f, 9.0f));
    TEST_ASSERT_EQUAL_FLOAT(9.4f, trace.peakPressure());
    trace.start();
    TEST_ASSERT_EQUAL_FLOAT(0.0f, trace.peakPressure());
    TEST_ASSERT_EQUAL(0, trace.samples().size());
}

void test_fill_follows_the_weight_else_the_time() {
    TEST_ASSERT_EQUAL_FLOAT(0.5f, fill(18.0f, 36.0f, 5.0f, 30.0f));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, fill(40.0f, 36.0f, 5.0f, 30.0f));
    TEST_ASSERT_EQUAL_FLOAT(0.25f, fill(0.0f, 0.0f, 7.5f, 30.0f));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, fill(0.0f, 0.0f, 7.5f, 0.0f));
}

void test_ratio_needs_a_dose() {
    TEST_ASSERT_EQUAL_FLOAT(2.0f, ratio(36.0f, 18.0f));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, ratio(36.0f, 0.0f));
}

void test_a_phase_length_out_of_range_is_bounded() {
    TEST_ASSERT_EQUAL_UINT32(1500, planLengthMs(1.5f));
    TEST_ASSERT_EQUAL_UINT32(0, planLengthMs(0.0f));
    TEST_ASSERT_EQUAL_UINT32(0, planLengthMs(-0.01f));
    TEST_ASSERT_EQUAL_UINT32(0, planLengthMs(NAN));
    TEST_ASSERT_EQUAL_UINT32(BREW_MAX_DURATION_MS, planLengthMs(1e9f));
    TEST_ASSERT_EQUAL_UINT32(BREW_MAX_DURATION_MS, planLengthMs(INFINITY));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_samples_closer_than_the_spacing_only_update_the_weight);
    RUN_TEST(test_a_long_shot_halves_the_list_and_doubles_the_spacing);
    RUN_TEST(test_peak_pressure_counts_every_reading);
    RUN_TEST(test_fill_follows_the_weight_else_the_time);
    RUN_TEST(test_ratio_needs_a_dose);
    RUN_TEST(test_a_phase_length_out_of_range_is_bounded);
    return UNITY_END();
}
