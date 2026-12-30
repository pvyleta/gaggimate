// Pins steam_refill: in Steam the pump's pressure limit is the Steam Pump Cutoff setting until the pressure falls from what
// the closed boiler held, then the resting pressure until the reading is back there. The resting pressure counts for no
// more than the saturation pressure at the steam target (fork/display/SteamRefill.h).
#include <unity.h>

#include <cmath>

#include <SteamRefill.h>

using namespace steam_refill;

void setUp() {}
void tearDown() {}

namespace {

constexpr float TARGET_C = 155.0f;
constexpr float CUTOFF_BAR = 2.0f;

// The tracker fed one reading every 100 ms, as the control loop does.
struct Boiler {
    Tracker tracker;
    uint32_t nowMs = 1000;
    float limit = 0.0f;

    float hold(float bar, float seconds, float targetC = TARGET_C, float cutoffBar = CUTOFF_BAR) {
        for (uint32_t end = nowMs + static_cast<uint32_t>(seconds * 1000.0f); nowMs < end; nowMs += 100)
            limit = tracker.limit(bar, targetC, cutoffBar, nowMs);
        return limit;
    }
};

void test_saturation_matches_the_steam_tables() {
    // Steam tables, absolute bar less 1.013: 120 C 1.985, 134 C 3.041, 145 C 4.155, 155 C 5.433, 170 C 7.917
    TEST_ASSERT_FLOAT_WITHIN(0.03f, 0.972f, saturationBar(120.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.03f, 2.028f, saturationBar(134.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.04f, 3.142f, saturationBar(145.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 4.420f, saturationBar(155.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.07f, 6.904f, saturationBar(170.0f));
}

void test_no_pressure_at_or_below_boiling() {
    TEST_ASSERT_EQUAL_FLOAT(0.0f, saturationBar(100.0f));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, saturationBar(20.0f));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, saturationBar(-300.0f));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, saturationBar(NAN));
}

void test_a_boiler_that_holds_its_pressure_keeps_the_setting() {
    Boiler b;
    TEST_ASSERT_EQUAL_FLOAT(CUTOFF_BAR, b.hold(4.2f, 60.0f));
    TEST_ASSERT_FALSE(b.tracker.isFeeding());
    TEST_ASSERT_EQUAL_FLOAT(4.2f, b.tracker.restingBar());
}

void test_a_fall_starts_the_pump_and_the_resting_pressure_stops_it() {
    Boiler b;
    b.hold(4.2f, 10.0f);
    // The wand opens: the pump is not asked for anything until the fall is DROP_BAR
    TEST_ASSERT_EQUAL_FLOAT(CUTOFF_BAR, b.hold(4.2f - DROP_BAR + 0.05f, 0.3f));
    // The owner's steaming of 2026-12-30 sat at 3.3 bar: the limit is the pressure from before, so the pump runs
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 4.2f, b.hold(3.3f, 0.3f));
    TEST_ASSERT_TRUE(b.tracker.isFeeding());
    // It keeps running for as long as the wand is open, and the resting pressure does not follow the reading down
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 4.2f, b.hold(3.3f, 120.0f));
    // The wand is shut and the pressure comes back: still running just short of it, stopped once it is there
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 4.2f, b.hold(4.0f, 1.0f));
    TEST_ASSERT_EQUAL_FLOAT(CUTOFF_BAR, b.hold(4.2f - BACK_BAR + 0.02f, 0.3f));
    TEST_ASSERT_FALSE(b.tracker.isFeeding());
}

void test_a_slow_fall_is_followed_and_starts_nothing() {
    Boiler b;
    b.hold(4.4f, 5.0f);
    // The boiler settles after heating up: 0.6 bar in 60 s, half of what the tracker follows
    for (float bar = 4.4f; bar > 3.8f; bar -= 0.01f)
        TEST_ASSERT_EQUAL_FLOAT(CUTOFF_BAR, b.hold(bar, 1.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 3.8f, b.tracker.restingBar());
    // A wand opened after that starts the pump from the new resting pressure
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 3.8f, b.hold(3.3f, 0.3f));
}

void test_a_rising_pressure_is_followed_at_once() {
    Boiler b;
    b.hold(3.0f, 1.0f);
    b.hold(4.0f, 0.2f);
    TEST_ASSERT_EQUAL_FLOAT(4.0f, b.tracker.restingBar());
}

void test_a_boiler_full_of_water_counts_as_the_steam_pressure_at_the_target() {
    // After a shot the closed boiler reads about 11.5 bar. The pump starts DROP_BAR below the saturation pressure at the
    // target, and is asked for no more than that pressure.
    Boiler b;
    const float ceiling = ceilingBar(TARGET_C);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 4.38f, ceiling);
    TEST_ASSERT_EQUAL_FLOAT(CUTOFF_BAR, b.hold(11.5f, 10.0f));
    TEST_ASSERT_EQUAL_FLOAT(CUTOFF_BAR, b.hold(ceiling - DROP_BAR + 0.05f, 0.3f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, ceiling, b.hold(3.3f, 30.0f));
    TEST_ASSERT_EQUAL_FLOAT(CUTOFF_BAR, b.hold(ceiling, 0.3f));
}

void test_a_wild_steam_target_asks_for_no_more_than_the_top() {
    TEST_ASSERT_EQUAL_FLOAT(MAX_LIMIT_BAR, ceilingBar(400.0f));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, ceilingBar(NAN));
    Boiler b;
    b.hold(11.5f, 1.0f, 400.0f);
    TEST_ASSERT_EQUAL_FLOAT(MAX_LIMIT_BAR, b.hold(3.3f, 1.0f, 400.0f));
    // No steam target to go by: the setting alone
    Boiler none;
    none.hold(4.2f, 1.0f, NAN);
    TEST_ASSERT_EQUAL_FLOAT(CUTOFF_BAR, none.hold(3.3f, 1.0f, NAN));
}

void test_the_setting_is_the_least_limit() {
    // Resting at 2.5 bar with a cutoff of 3: the fall changes nothing, the pump runs below 3 bar as before
    Boiler b;
    b.hold(2.5f, 5.0f, TARGET_C, 3.0f);
    TEST_ASSERT_EQUAL_FLOAT(3.0f, b.hold(1.5f, 5.0f, TARGET_C, 3.0f));
}

void test_a_cutoff_of_zero_stays_no_limit() {
    Boiler b;
    b.hold(4.2f, 5.0f, TARGET_C, 0.0f);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, b.hold(3.3f, 5.0f, TARGET_C, 0.0f));
    TEST_ASSERT_FALSE(b.tracker.isFeeding());
}

void test_a_missing_reading_keeps_the_setting_and_what_was_known() {
    Boiler b;
    b.hold(4.2f, 5.0f);
    TEST_ASSERT_EQUAL_FLOAT(CUTOFF_BAR, b.hold(NAN, 2.0f));
    TEST_ASSERT_EQUAL_FLOAT(4.2f, b.tracker.restingBar());
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 4.2f, b.hold(3.3f, 0.3f));
}

void test_a_stalled_loop_is_not_taken_for_a_slow_fall() {
    // One pass after 60 s without any: the resting pressure gives way by one second's worth, so the fall still counts
    Boiler b;
    b.hold(4.2f, 5.0f);
    b.nowMs += 60000;
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 4.2f, b.hold(3.3f, 0.1f));
}

void test_a_new_steaming_starts_from_the_pressure_it_finds() {
    Boiler b;
    b.hold(4.2f, 5.0f);
    b.hold(3.3f, 5.0f);
    TEST_ASSERT_TRUE(b.tracker.isFeeding());
    b.tracker.reset();
    TEST_ASSERT_EQUAL_FLOAT(CUTOFF_BAR, b.hold(3.3f, 5.0f));
    TEST_ASSERT_EQUAL_FLOAT(3.3f, b.tracker.restingBar());
}

} // namespace

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_saturation_matches_the_steam_tables);
    RUN_TEST(test_no_pressure_at_or_below_boiling);
    RUN_TEST(test_a_boiler_that_holds_its_pressure_keeps_the_setting);
    RUN_TEST(test_a_fall_starts_the_pump_and_the_resting_pressure_stops_it);
    RUN_TEST(test_a_slow_fall_is_followed_and_starts_nothing);
    RUN_TEST(test_a_rising_pressure_is_followed_at_once);
    RUN_TEST(test_a_boiler_full_of_water_counts_as_the_steam_pressure_at_the_target);
    RUN_TEST(test_a_wild_steam_target_asks_for_no_more_than_the_top);
    RUN_TEST(test_the_setting_is_the_least_limit);
    RUN_TEST(test_a_cutoff_of_zero_stays_no_limit);
    RUN_TEST(test_a_missing_reading_keeps_the_setting_and_what_was_known);
    RUN_TEST(test_a_stalled_loop_is_not_taken_for_a_slow_fall);
    RUN_TEST(test_a_new_steaming_starts_from_the_pressure_it_finds);
    return UNITY_END();
}
