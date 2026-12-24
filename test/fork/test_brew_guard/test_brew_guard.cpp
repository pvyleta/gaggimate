// Pins BrewGuard: which boiler temperatures hold a shot, which ask first, and when a run of cold water through the boiler
// ends (fork/display/BrewGuard.h, #470).
#include <unity.h>

#include <BrewGuard.h>

using namespace brew_guard;

void setUp() {}
void tearDown() {}

namespace {

constexpr float TARGET = 93.0f;
constexpr uint32_t STEP_MS = 100;

// Runs a cooling whose reading falls `rate` C/s from `from`; returns how it ended, with the time in `atMs`.
template <class Temp> Result run(Cooling &c, uint32_t t0, Temp temp, uint32_t &atMs, uint32_t tankLowFromMs = UINT32_MAX) {
    c.start(t0, temp(0), TARGET);
    for (uint32_t ms = STEP_MS; ms <= 120000; ms += STEP_MS) {
        const Result r = c.update(t0 + ms, temp(ms), ms >= tankLowFromMs);
        if (r != Result::None) {
            atMs = ms;
            return r;
        }
    }
    return Result::None;
}

void test_a_shot_is_held_above_98_only() {
    TEST_ASSERT_FALSE(tooHot(93.0f, TARGET));
    TEST_ASSERT_FALSE(tooHot(98.0f, TARGET));
    TEST_ASSERT_TRUE(tooHot(98.1f, TARGET));
    TEST_ASSERT_TRUE(tooHot(98.1f, 80.0f));
    TEST_ASSERT_TRUE(tooHot(157.0f, TARGET));
    TEST_ASSERT_FALSE(tooHot(0.0f, TARGET)); // no reading: the start asks instead
}

void test_a_profile_above_96_raises_the_limit_to_2_above_it() {
    TEST_ASSERT_EQUAL_FLOAT(98.0f, brewLimit(96.0f));
    TEST_ASSERT_EQUAL_FLOAT(99.0f, brewLimit(97.0f));
    TEST_ASSERT_FALSE(tooHot(102.0f, 100.0f));
    TEST_ASSERT_TRUE(tooHot(102.1f, 100.0f));
}

void test_a_shot_off_the_target_asks_on_both_sides() {
    TEST_ASSERT_FALSE(offTarget(93.0f, TARGET));
    TEST_ASSERT_FALSE(offTarget(95.0f, TARGET));
    TEST_ASSERT_FALSE(offTarget(91.0f, TARGET));
    TEST_ASSERT_TRUE(offTarget(95.1f, TARGET));
    TEST_ASSERT_TRUE(offTarget(90.9f, TARGET));
    TEST_ASSERT_TRUE(offTarget(93.0f, 88.0f)); // another drink with a lower target
    TEST_ASSERT_TRUE(offTarget(0.0f, TARGET));
    TEST_ASSERT_TRUE(offTarget(NAN, TARGET));
}

void test_cooling_is_offered_when_it_helps() {
    TEST_ASSERT_TRUE(coolingUseful(157.0f, TARGET));
    TEST_ASSERT_TRUE(coolingUseful(99.1f, 97.0f));
    TEST_ASSERT_TRUE(coolingUseful(93.1f, 88.0f));
    TEST_ASSERT_FALSE(coolingUseful(95.0f, TARGET));
    TEST_ASSERT_FALSE(coolingUseful(20.0f, TARGET));
}

void test_cooling_ends_at_the_target() {
    Cooling c;
    uint32_t at = 0;
    const Result r = run(c, 5000, [](uint32_t ms) { return 157.0f - 0.004f * static_cast<float>(ms); }, at);
    TEST_ASSERT_EQUAL(Result::Cooled, r);
    TEST_ASSERT_UINT32_WITHIN(200, 16500, at); // 64 C at 4 C/s, and half a second at the target
    TEST_ASSERT_FALSE(c.isRunning());
}

void test_one_low_or_missing_reading_does_not_end_it() {
    Cooling c;
    c.start(0, 120.0f, TARGET);
    TEST_ASSERT_EQUAL(Result::None, c.update(100, 60.0f, false));
    TEST_ASSERT_EQUAL(Result::None, c.update(200, 119.0f, false));
    TEST_ASSERT_EQUAL(Result::None, c.update(300, 0.0f, false));
    TEST_ASSERT_EQUAL(Result::None, c.update(1000, 0.0f, false));
    TEST_ASSERT_TRUE(c.isRunning());
}

void test_a_boiler_that_does_not_cool_ends_it() {
    Cooling c;
    uint32_t at = 0;
    // The steam valve shut or the tank empty: the boiler only loses heat to the room.
    TEST_ASSERT_EQUAL(Result::Stalled, run(c, 0, [](uint32_t ms) { return 157.0f - 0.00006f * static_cast<float>(ms); }, at));
    TEST_ASSERT_EQUAL_UINT32(STALL_MS, at);
}

void test_a_tank_that_runs_dry_on_the_way_ends_it() {
    Cooling c;
    uint32_t at = 0;
    TEST_ASSERT_EQUAL(Result::Stalled,
                      run(c, 0, [](uint32_t ms) { return ms < 8000 ? 157.0f - 0.004f * static_cast<float>(ms) : 125.0f; }, at));
    TEST_ASSERT_UINT32_WITHIN(600, 8000 + STALL_MS, at);
}

void test_readings_that_stop_coming_end_it() {
    Cooling c;
    uint32_t at = 0;
    TEST_ASSERT_EQUAL(Result::Stalled, run(c, 0, [](uint32_t ms) { return ms == 0 ? 157.0f : 0.0f; }, at));
    TEST_ASSERT_EQUAL_UINT32(STALL_MS, at);
}

void test_a_low_tank_ends_it_at_once() {
    Cooling c;
    uint32_t at = 0;
    TEST_ASSERT_EQUAL(Result::TankLow, run(c, 0, [](uint32_t ms) { return 157.0f - 0.002f * static_cast<float>(ms); }, at, 3000));
    TEST_ASSERT_EQUAL_UINT32(3000, at);
}

void test_it_never_runs_longer_than_its_limit() {
    Cooling c;
    uint32_t at = 0;
    TEST_ASSERT_EQUAL(Result::TimedOut,
                      run(c, UINT32_MAX - 30000, [](uint32_t ms) { return 157.0f - 0.0005f * static_cast<float>(ms); }, at));
    TEST_ASSERT_EQUAL_UINT32(COOLING_MAX_S * 1000UL, at); // across the wrap of millis()
}

void test_a_stop_by_hand_is_its_result_and_an_end_by_itself_keeps_its_own() {
    Cooling c;
    c.start(0, 157.0f, TARGET);
    c.stopped(1000);
    TEST_ASSERT_EQUAL(Result::Stopped, c.lastResult(1500));
    TEST_ASSERT_EQUAL(Result::None, c.lastResult(1000 + RESULT_SHOWN_MS));

    c.start(200000, 94.0f, TARGET);
    c.update(200100, 92.0f, false);
    TEST_ASSERT_EQUAL(Result::Cooled, c.update(200700, 92.0f, false));
    c.stopped(200700); // the process ends right after
    TEST_ASSERT_EQUAL(Result::Cooled, c.lastResult(200800));
    c.forget();
    TEST_ASSERT_EQUAL(Result::None, c.lastResult(200800));
}

void test_the_time_left_while_cooling() {
    Cooling c;
    TEST_ASSERT_EQUAL_INT32(-1, c.secondsLeft(0));
    c.start(0, 157.0f, TARGET);
    TEST_ASSERT_EQUAL_INT32(-1, c.secondsLeft(0));
    for (uint32_t ms = STEP_MS; ms <= 8000; ms += STEP_MS)
        c.update(ms, 157.0f - 0.004f * static_cast<float>(ms), false);
    TEST_ASSERT_INT32_WITHIN(3, 9, c.secondsLeft(8000)); // 32 C at 4 C/s are 8 s; the fall is taken to slow down a little
}

void test_the_time_to_the_limit_follows_the_measured_fall() {
    FallEstimate e(5000);
    // The owner's boiler on 2026-12-24: 157 to 93 C in about 17 minutes.
    const float tau = 1538.0f;
    const auto temp = [tau](uint32_t ms) { return 25.0f + 132.0f * std::exp(-static_cast<float>(ms) / 1000.0f / tau); };
    for (uint32_t ms = 0; ms <= 20000; ms += 100)
        e.add(ms, temp(ms));
    TEST_ASSERT_EQUAL_INT32(-1, e.secondsTo(98.0f)); // too early to tell
    for (uint32_t ms = 20100; ms <= 60000; ms += 100)
        e.add(ms, temp(ms));
    TEST_ASSERT_INT32_WITHIN(10, 911 - 60, e.secondsTo(98.0f));
    TEST_ASSERT_EQUAL_INT32(0, e.secondsTo(156.0f));
}

void test_no_time_for_a_boiler_that_holds_or_heats() {
    FallEstimate e(5000);
    for (uint32_t ms = 0; ms <= 60000; ms += 5000)
        e.add(ms, 155.0f);
    TEST_ASSERT_EQUAL_INT32(-1, e.secondsTo(98.0f));
    e.add(65000, 158.0f); // heats: the readings before it are dropped
    e.add(70000, 157.0f);
    TEST_ASSERT_EQUAL_INT32(-1, e.secondsTo(98.0f));
}

} // namespace

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_a_shot_is_held_above_98_only);
    RUN_TEST(test_a_profile_above_96_raises_the_limit_to_2_above_it);
    RUN_TEST(test_a_shot_off_the_target_asks_on_both_sides);
    RUN_TEST(test_cooling_is_offered_when_it_helps);
    RUN_TEST(test_cooling_ends_at_the_target);
    RUN_TEST(test_one_low_or_missing_reading_does_not_end_it);
    RUN_TEST(test_a_boiler_that_does_not_cool_ends_it);
    RUN_TEST(test_a_tank_that_runs_dry_on_the_way_ends_it);
    RUN_TEST(test_readings_that_stop_coming_end_it);
    RUN_TEST(test_a_low_tank_ends_it_at_once);
    RUN_TEST(test_it_never_runs_longer_than_its_limit);
    RUN_TEST(test_a_stop_by_hand_is_its_result_and_an_end_by_itself_keeps_its_own);
    RUN_TEST(test_the_time_left_while_cooling);
    RUN_TEST(test_the_time_to_the_limit_follows_the_measured_fall);
    RUN_TEST(test_no_time_for_a_boiler_that_holds_or_heats);
    return UNITY_END();
}
