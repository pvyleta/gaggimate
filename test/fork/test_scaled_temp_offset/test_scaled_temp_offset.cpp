// Pins ScaledTempOffset: the Temperature Offset fades from 0 at room temperature to whole at brew temperature, stays whole
// above it, and the heater's setpoint is the exact inverse of the shown temperature (fork/display/ScaledTempOffset.h).
#include <unity.h>

#include <ScaledTempOffset.h>

using namespace ScaledTempOffset;

void setUp() {}
void tearDown() {}

namespace {

constexpr float EPS = 0.001f;

void test_no_offset_at_or_below_room_temperature() {
    TEST_ASSERT_FLOAT_WITHIN(EPS, 24.0f, toShown(24.0f, 10.0f));
    TEST_ASSERT_FLOAT_WITHIN(EPS, 15.0f, toShown(15.0f, 10.0f));
    TEST_ASSERT_FLOAT_WITHIN(EPS, 20.0f, toBoiler(20.0f, 10.0f));
}

void test_an_off_heater_stays_off() { TEST_ASSERT_FLOAT_WITHIN(EPS, 0.0f, toBoiler(0.0f, 10.0f)); }

void test_whole_offset_at_brew_temperature() {
    TEST_ASSERT_FLOAT_WITHIN(EPS, 95.0f, toShown(105.0f, 10.0f));
    TEST_ASSERT_FLOAT_WITHIN(EPS, 105.0f, toBoiler(95.0f, 10.0f));
}

void test_scales_in_between() {
    // 93 C with offset 10: 24 + 69 * 81 / 71
    TEST_ASSERT_FLOAT_WITHIN(EPS, 24.0f + 69.0f * 81.0f / 71.0f, toBoiler(93.0f, 10.0f));
    // halfway up the span, half the offset
    TEST_ASSERT_FLOAT_WITHIN(EPS, 59.5f + 5.0f, toBoiler(59.5f, 10.0f));
}

void test_whole_offset_for_steam() {
    TEST_ASSERT_FLOAT_WITHIN(EPS, 150.0f, toBoiler(140.0f, 10.0f));
    TEST_ASSERT_FLOAT_WITHIN(EPS, 140.0f, toShown(150.0f, 10.0f));
}

void test_setpoint_and_shown_are_inverses() {
    const float offsets[] = {-10.0f, 0.0f, 5.0f, 10.0f, 20.0f};
    for (float offset : offsets) {
        for (float t = 0.0f; t <= 160.0f; t += 0.5f) {
            TEST_ASSERT_FLOAT_WITHIN(EPS, t, toShown(toBoiler(t, offset), offset));
        }
    }
}

void test_shown_rises_with_the_boiler() {
    const float offsets[] = {-10.0f, 10.0f};
    for (float offset : offsets) {
        float previous = toShown(0.0f, offset);
        for (float b = 0.5f; b <= 160.0f; b += 0.5f) {
            const float shown = toShown(b, offset);
            TEST_ASSERT_TRUE(shown > previous);
            previous = shown;
        }
    }
}

void test_a_negative_offset_scales_too() {
    TEST_ASSERT_FLOAT_WITHIN(EPS, 85.0f, toBoiler(95.0f, -10.0f));
    TEST_ASSERT_FLOAT_WITHIN(EPS, 95.0f, toShown(85.0f, -10.0f));
    TEST_ASSERT_FLOAT_WITHIN(EPS, 24.0f, toShown(24.0f, -10.0f));
}

void test_an_offset_too_negative_to_scale_applies_whole() {
    TEST_ASSERT_FLOAT_WITHIN(EPS, 15.0f, toBoiler(95.0f, -80.0f));
    TEST_ASSERT_FLOAT_WITHIN(EPS, 95.0f, toShown(15.0f, -80.0f));
}

} // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_no_offset_at_or_below_room_temperature);
    RUN_TEST(test_an_off_heater_stays_off);
    RUN_TEST(test_whole_offset_at_brew_temperature);
    RUN_TEST(test_scales_in_between);
    RUN_TEST(test_whole_offset_for_steam);
    RUN_TEST(test_setpoint_and_shown_are_inverses);
    RUN_TEST(test_shown_rises_with_the_boiler);
    RUN_TEST(test_a_negative_offset_scales_too);
    RUN_TEST(test_an_offset_too_negative_to_scale_applies_whole);
    return UNITY_END();
}
