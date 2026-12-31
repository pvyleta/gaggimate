// Pins the power cap of long pump runs (fork/display/PumpDuty.h).
#include <unity.h>

#include <PumpDuty.h>

using namespace pump_duty;

void setUp() {}
void tearDown() {}

namespace {
const float MEASURED[4] = {9.68f, 4.86f, NAN, NAN}; // the flow at 1 and 9 bar
}

void test_only_long_phases_of_tool_programs_are_capped() {
    TEST_ASSERT_TRUE(longRun(true, 182.0f));
    TEST_ASSERT_FALSE(longRun(true, 120.0f));
    TEST_ASSERT_FALSE(longRun(false, 182.0f)); // a shot follows its profile
}

void test_the_cap_is_a_share_of_the_full_flow() {
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.6f * 9.68f, cappedFlow(0.0f, MEASURED, 1.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.6f * 4.86f, cappedFlow(0.0f, MEASURED, 9.0f));
    const float poly[4] = {0.0f, 0.0f, -0.6f, 10.0f};
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.6f * 9.4f, cappedFlow(0.0f, poly, 1.0f));
}

void test_a_lower_limit_stays() {
    TEST_ASSERT_EQUAL_FLOAT(2.0f, cappedFlow(2.0f, MEASURED, 1.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.6f * 9.68f, cappedFlow(9.0f, MEASURED, 1.0f));
}

void test_a_missing_calibration_still_caps() {
    const float none[4] = {NAN, NAN, NAN, NAN};
    const float zero[4] = {0.0f, 0.0f, NAN, NAN};
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.6f * kDefaultOneBarMlS, cappedFlow(0.0f, none, 1.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.6f * kDefaultOneBarMlS, cappedFlow(0.0f, zero, 1.0f));
}

void test_a_fixed_power_is_capped() {
    TEST_ASSERT_EQUAL_FLOAT(60.0f, cappedPower(100.0f));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, cappedPower(0.0f)); // a pause stays one
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_only_long_phases_of_tool_programs_are_capped);
    RUN_TEST(test_the_cap_is_a_share_of_the_full_flow);
    RUN_TEST(test_a_lower_limit_stays);
    RUN_TEST(test_a_missing_calibration_still_caps);
    RUN_TEST(test_a_fixed_power_is_capped);
    return UNITY_END();
}
