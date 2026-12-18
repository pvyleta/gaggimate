// Pins when the wide display counts the machine as warm (fork/display/WarmUp.h): the boiler at target for the hold
// time, no hold for a boiler already hot at the start, and the drinks shown for a minute after a touch.
#include <unity.h>

#include <WarmUp.h>

using namespace warm_up;

void setUp() {}
void tearDown() {}

namespace {

constexpr uint32_t kMin = 60u * 1000u;

void test_a_cold_start_heats_then_holds_then_is_warm() {
    Tracker t;
    t.update(0, 22, 93);
    TEST_ASSERT_EQUAL(Phase::Heating, t.phase());
    TEST_ASSERT_EQUAL_FLOAT(0.0f, t.progress(0));
    t.update(2 * kMin, 57.5f, 93);
    TEST_ASSERT_EQUAL(Phase::Heating, t.phase());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.25f, t.progress(2 * kMin));
    t.update(5 * kMin, 92.0f, 93); // within the band
    TEST_ASSERT_EQUAL(Phase::Holding, t.phase());
    TEST_ASSERT_EQUAL_UINT32(kHoldMs, t.remainingMs(5 * kMin));
    t.update(10 * kMin, 93.5f, 93);
    TEST_ASSERT_EQUAL_UINT32(5 * kMin, t.remainingMs(10 * kMin));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.75f, t.progress(10 * kMin));
    t.update(15 * kMin, 93, 93);
    TEST_ASSERT_TRUE(t.warm());
    TEST_ASSERT_EQUAL_FLOAT(1.0f, t.progress(15 * kMin));
}

void test_dropping_out_of_the_band_restarts_the_hold() {
    Tracker t;
    t.update(0, 22, 93);
    t.update(5 * kMin, 93, 93);
    t.update(8 * kMin, 85, 93); // a flush before the group is warm
    TEST_ASSERT_EQUAL(Phase::Heating, t.phase());
    t.update(9 * kMin, 93, 93);
    TEST_ASSERT_EQUAL_UINT32(kHoldMs, t.remainingMs(9 * kMin));
}

void test_warm_stays_warm() {
    Tracker t;
    t.update(0, 93, 93); // hot at the start
    TEST_ASSERT_TRUE(t.warm());
    t.update(kMin, 80, 93); // a shot pulls the boiler down
    TEST_ASSERT_TRUE(t.warm());
    t.reset(); // standby
    t.update(2 * kMin, 40, 93);
    TEST_ASSERT_FALSE(t.warm());
}

void test_a_hot_boiler_at_the_start_skips_the_hold() {
    Tracker t;
    t.update(0, 85, 93);
    TEST_ASSERT_EQUAL(Phase::Heating, t.phase());
    t.update(30000, 92, 93);
    TEST_ASSERT_TRUE(t.warm());
}

void test_no_reading_yet_does_not_decide_the_hold() {
    Tracker t;
    t.update(0, 0, 93); // the controller has not sent a reading yet
    t.update(250, 85, 93);
    t.update(30000, 92, 93);
    TEST_ASSERT_TRUE(t.warm()); // the first real reading was hot, so no hold
}

void test_the_number_comes_back_a_minute_after_a_touch() {
    TEST_ASSERT_TRUE(showNumber(false, 1000, 0, false));
    TEST_ASSERT_FALSE(showNumber(false, 10 * 1000, 5 * 1000, true));
    TEST_ASSERT_TRUE(showNumber(false, 5 * 1000 + kIdleMs, 5 * 1000, true));
    TEST_ASSERT_FALSE(showNumber(true, 1000, 0, false)); // warm: never the number
}

void test_a_shorter_hold() {
    Tracker t(10000);
    t.update(0, 30, 95);
    t.update(1000, 94, 95);
    t.update(10999, 94, 95);
    TEST_ASSERT_FALSE(t.warm());
    t.update(11000, 94, 95);
    TEST_ASSERT_TRUE(t.warm());
    t.reset();
    t.update(20000, 30, 95);
    t.update(21000, 95, 95);
    t.update(31000, 95, 95);
    TEST_ASSERT_TRUE(t.warm()); // reset keeps the hold time
}

void test_colour_fraction() {
    TEST_ASSERT_EQUAL_FLOAT(0.0f, colourFraction(20, 93));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.5f, colourFraction(59, 93));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, colourFraction(120, 93));
}

} // namespace

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_a_cold_start_heats_then_holds_then_is_warm);
    RUN_TEST(test_dropping_out_of_the_band_restarts_the_hold);
    RUN_TEST(test_warm_stays_warm);
    RUN_TEST(test_a_hot_boiler_at_the_start_skips_the_hold);
    RUN_TEST(test_no_reading_yet_does_not_decide_the_hold);
    RUN_TEST(test_the_number_comes_back_a_minute_after_a_touch);
    RUN_TEST(test_a_shorter_hold);
    RUN_TEST(test_colour_fraction);
    return UNITY_END();
}
