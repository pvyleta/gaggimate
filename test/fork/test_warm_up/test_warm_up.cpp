// Pins when the wide display counts the machine as warm (fork/display/WarmUp.h): the boiler at target with shots
// allowed, the time-to-target estimate from the rise, and the drinks shown for a minute after a touch.
#include <unity.h>

#include <WarmUp.h>

using namespace warm_up;

void setUp() {}
void tearDown() {}

namespace {

constexpr uint32_t kSec = 1000u;

void test_a_cold_start_is_warm_at_the_target() {
    Tracker t;
    t.update(0, 25, 93);
    TEST_ASSERT_FALSE(t.warm());
    t.update(60 * kSec, 60, 93);
    TEST_ASSERT_FALSE(t.warm());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 35.0f / 68.0f, t.progress());
    t.update(120 * kSec, 92, 93); // within the band
    TEST_ASSERT_TRUE(t.warm());
    TEST_ASSERT_EQUAL_FLOAT(1.0f, t.progress());
}

void test_a_boost_passing_the_target_is_not_warm_until_it_is_back() {
    Tracker t;
    t.update(0, 25, 93, true);
    t.update(60 * kSec, 93, 93, true); // on the way up to the boost's peak
    TEST_ASSERT_FALSE(t.warm());
    t.update(120 * kSec, 122, 93, true);
    TEST_ASSERT_FALSE(t.warm());
    t.update(300 * kSec, 95, 93, true); // coasting down, still held
    TEST_ASSERT_FALSE(t.warm());
    t.update(310 * kSec, 94, 93, false); // shots allowed
    TEST_ASSERT_TRUE(t.warm());
}

void test_warm_stays_warm() {
    Tracker t;
    t.update(0, 93, 93);
    TEST_ASSERT_TRUE(t.warm());
    t.update(kSec, 80, 93); // a dip after a shot
    TEST_ASSERT_TRUE(t.warm());
}

void test_standby_forgets_and_a_cold_wake_is_not_warm() {
    Tracker t;
    t.update(0, 93, 93);
    TEST_ASSERT_TRUE(t.warm());
    t.update(kSec, 55, 0, false, true); // standby's target is 0, below any boiler
    TEST_ASSERT_FALSE(t.warm());
    t.update(2 * kSec, 55, 93); // on again, with no standby update in between
    TEST_ASSERT_FALSE(t.warm());
    TEST_ASSERT_EQUAL_FLOAT(0.0f, t.progress());
}

void test_no_reading_yet_decides_nothing() {
    Tracker t;
    t.update(0, 0, 93);
    TEST_ASSERT_FALSE(t.warm());
    TEST_ASSERT_EQUAL_FLOAT(0.0f, t.progress());
}

void test_the_time_to_target_comes_from_the_rise() {
    Tracker t;
    t.update(0, 30, 93);
    TEST_ASSERT_EQUAL_UINT32(0, t.secondsToTarget());  // no rise measured yet
    t.update(30 * kSec, 45, 93);                       // 0.5 C/s
    TEST_ASSERT_EQUAL_UINT32(93, t.secondsToTarget()); // (93 - 1.5 - 45) / 0.5
    t.update(60 * kSec, 45.2f, 93);                    // barely rising: no estimate
    TEST_ASSERT_EQUAL_UINT32(0, t.secondsToTarget());
}

void test_the_number_comes_back_a_minute_after_a_touch() {
    TEST_ASSERT_TRUE(showNumber(false, 100 * kSec, 0, false));
    TEST_ASSERT_FALSE(showNumber(false, 30 * kSec, 0, true));
    TEST_ASSERT_TRUE(showNumber(false, 61 * kSec, 0, true));
    TEST_ASSERT_FALSE(showNumber(true, 100 * kSec, 0, false));
}

void test_colour_fractions() {
    TEST_ASSERT_EQUAL_FLOAT(0.0f, colourFraction(20, 93));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.5f, colourFraction(59, 93));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, colourFraction(120, 93));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, hotFraction(90, 93));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.5f, hotFraction(107.5f, 93));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, hotFraction(130, 93));
}

} // namespace

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_a_cold_start_is_warm_at_the_target);
    RUN_TEST(test_a_boost_passing_the_target_is_not_warm_until_it_is_back);
    RUN_TEST(test_warm_stays_warm);
    RUN_TEST(test_standby_forgets_and_a_cold_wake_is_not_warm);
    RUN_TEST(test_no_reading_yet_decides_nothing);
    RUN_TEST(test_the_time_to_target_comes_from_the_rise);
    RUN_TEST(test_the_number_comes_back_a_minute_after_a_touch);
    RUN_TEST(test_colour_fractions);
    return UNITY_END();
}
