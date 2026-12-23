// Unit tests: temperature offset scaling between the boiler reading and the shown temperature.
// Host-side, no ESP32/Arduino runtime — pio test -e native -f test_temperature_offset.

#include <unity.h>

#include <initializer_list>

#include "display/core/temperature_offset.h"

using namespace TemperatureOffset;

void setUp() { /* no shared fixture state */ }
void tearDown() { /* no shared fixture state */ }

void test_zero_offset_is_identity() {
    for (float t : {0.0f, 25.0f, 50.0f, 93.0f, 140.0f}) {
        TEST_ASSERT_EQUAL_FLOAT(t, shownTemperature(t, 0.0f));
        TEST_ASSERT_EQUAL_FLOAT(t, boilerSetpoint(t, 0.0f));
    }
}

void test_offset_applies_whole_from_full_from_c() {
    TEST_ASSERT_EQUAL_FLOAT(FULL_FROM_C + 10.0f, boilerSetpoint(FULL_FROM_C, 10.0f));
    TEST_ASSERT_EQUAL_FLOAT(110.0f, boilerSetpoint(100.0f, 10.0f));
    TEST_ASSERT_EQUAL_FLOAT(150.0f, boilerSetpoint(140.0f, 10.0f));
    TEST_ASSERT_EQUAL_FLOAT(FULL_FROM_C, shownTemperature(FULL_FROM_C + 10.0f, 10.0f));
    TEST_ASSERT_EQUAL_FLOAT(100.0f, shownTemperature(110.0f, 10.0f));
    TEST_ASSERT_EQUAL_FLOAT(140.0f, shownTemperature(150.0f, 10.0f));
}

void test_cold_machine_shows_its_real_temperature() {
    TEST_ASSERT_EQUAL_FLOAT(24.0f, shownTemperature(24.0f, 10.0f));
    TEST_ASSERT_EQUAL_FLOAT(AMBIENT_C, shownTemperature(AMBIENT_C, 10.0f));
    TEST_ASSERT_EQUAL_FLOAT(20.0f, boilerSetpoint(20.0f, 10.0f));
}

void test_offset_scales_linearly_in_between() {
    const float mid = (AMBIENT_C + FULL_FROM_C) / 2.0f;
    TEST_ASSERT_EQUAL_FLOAT(mid + 5.0f, boilerSetpoint(mid, 10.0f));
    TEST_ASSERT_EQUAL_FLOAT(mid - 2.0f, boilerSetpoint(mid, -4.0f));
    TEST_ASSERT_EQUAL_FLOAT(97.0f, boilerSetpoint(88.0f, 10.0f));
}

void test_shown_is_inverse_of_setpoint() {
    for (float offset : {-20.0f, -4.0f, 3.0f, 10.0f, 25.0f}) {
        for (float target = 0.0f; target <= 160.0f; target += 0.5f) {
            TEST_ASSERT_FLOAT_WITHIN(1e-3f, target, shownTemperature(boilerSetpoint(target, offset), offset));
        }
    }
}

void test_shown_temperature_is_continuous_and_rising() {
    for (float offset : {-20.0f, 10.0f}) {
        float previous = shownTemperature(0.0f, offset);
        for (float boiler = 0.1f; boiler <= 160.0f; boiler += 0.1f) {
            const float shown = shownTemperature(boiler, offset);
            TEST_ASSERT_TRUE(shown > previous);
            TEST_ASSERT_TRUE(shown - previous < 0.2f);
            previous = shown;
        }
    }
}

void test_large_negative_offset_applies_whole() {
    const float offset = -SPAN_C;
    TEST_ASSERT_EQUAL_FLOAT(50.0f + offset, boilerSetpoint(50.0f, offset));
    TEST_ASSERT_EQUAL_FLOAT(50.0f - offset, shownTemperature(50.0f, offset));
}

void test_largest_negative_offset_that_still_scales() {
    const float offset = 1.0f - SPAN_C;
    TEST_ASSERT_EQUAL_FLOAT(AMBIENT_C + (50.0f - AMBIENT_C) / SPAN_C, boilerSetpoint(50.0f, offset));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_zero_offset_is_identity);
    RUN_TEST(test_offset_applies_whole_from_full_from_c);
    RUN_TEST(test_cold_machine_shows_its_real_temperature);
    RUN_TEST(test_offset_scales_linearly_in_between);
    RUN_TEST(test_shown_is_inverse_of_setpoint);
    RUN_TEST(test_shown_temperature_is_continuous_and_rising);
    RUN_TEST(test_large_negative_offset_applies_whole);
    RUN_TEST(test_largest_negative_offset_that_still_scales);
    return UNITY_END();
}
