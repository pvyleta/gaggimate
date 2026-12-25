// Pins BrewGuard: which boiler temperatures hold a shot, which ask first, and when a run of cold water through the boiler
// ends (fork/display/BrewGuard.h, #470).
#include <unity.h>

#include <BrewGuard.h>

#include <cstdio>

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

// Three falls of the owner's boiler to 98 C, logged on 2026-12-24 and 25 (BENCH, #495): shown temperatures every 5 s from
// the moment the heater went off. After 20 s of heating towards steam only the boiler was hot; after a milk drink the
// group was too, and the fall takes four times as long.
constexpr float AFTER_20_S_OF_STEAM[] = {105.55f, 112.02f, 116.73f, 118.62f, 118.33f, 117.17f, 115.79f, 114.31f, 113.09f, 111.92f,
                                         111.07f, 110.25f, 109.49f, 108.84f, 108.32f, 107.64f, 107.07f, 106.64f, 106.15f, 105.77f,
                                         105.33f, 104.97f, 104.55f, 104.11f, 103.83f, 103.49f, 103.18f, 102.84f, 102.59f, 102.15f,
                                         101.89f, 101.50f, 101.25f, 101.01f, 100.76f, 100.52f, 100.21f, 99.97f,  99.61f,  99.41f,
                                         99.13f,  98.83f,  98.61f,  98.33f,  98.14f,  97.97f};
constexpr float AFTER_A_MILK_DRINK[] = {
    156.89f, 157.55f, 156.27f, 154.98f, 152.47f, 150.18f, 148.03f, 146.39f, 144.72f, 143.00f, 141.61f, 140.32f, 139.09f, 137.95f,
    136.86f, 135.76f, 134.93f, 133.92f, 133.06f, 132.23f, 131.44f, 130.61f, 129.85f, 129.08f, 128.32f, 127.54f, 126.82f, 126.16f,
    125.49f, 124.88f, 124.28f, 123.69f, 123.11f, 122.57f, 122.09f, 121.67f, 121.20f, 120.78f, 120.29f, 119.75f, 119.40f, 119.02f,
    118.72f, 118.41f, 117.96f, 117.55f, 117.19f, 116.93f, 116.56f, 116.27f, 115.99f, 115.69f, 115.37f, 115.11f, 114.84f, 114.53f,
    114.30f, 114.06f, 113.79f, 113.50f, 113.22f, 112.96f, 112.68f, 112.39f, 112.13f, 111.84f, 111.59f, 111.36f, 111.27f, 110.96f,
    110.68f, 110.43f, 110.17f, 109.92f, 109.68f, 109.43f, 109.24f, 109.07f, 108.85f, 108.67f, 108.44f, 108.22f, 108.02f, 107.81f,
    107.56f, 107.49f, 107.19f, 106.95f, 106.67f, 106.50f, 106.30f, 106.18f, 106.03f, 105.82f, 105.61f, 105.51f, 105.34f, 105.14f,
    104.92f, 104.78f, 104.64f, 104.52f, 104.42f, 104.26f, 104.01f, 103.79f, 103.67f, 103.51f, 103.30f, 103.26f, 103.11f, 102.91f,
    102.76f, 102.62f, 102.52f, 102.38f, 102.27f, 102.20f, 102.07f, 101.88f, 101.66f, 101.53f, 101.47f, 101.29f, 101.22f, 100.98f,
    100.77f, 100.68f, 100.51f, 100.50f, 100.40f, 100.13f, 100.01f, 99.97f,  99.76f,  99.60f,  99.51f,  99.45f,  99.27f,  99.22f,
    99.04f,  98.87f,  98.74f,  98.55f,  98.50f,  98.40f,  98.26f,  98.14f,  98.03f,  97.85f};
constexpr float AFTER_A_SECOND_MILK_DRINK[] = {
    148.47f, 148.10f, 146.92f, 144.97f, 142.89f, 140.96f, 139.16f, 137.62f, 136.31f, 135.17f, 134.10f, 133.11f, 132.26f, 131.46f,
    130.77f, 130.08f, 129.39f, 128.76f, 128.17f, 127.53f, 127.01f, 126.54f, 126.04f, 125.53f, 125.03f, 124.53f, 124.14f, 123.77f,
    123.30f, 122.89f, 122.43f, 121.98f, 121.63f, 121.27f, 120.84f, 120.46f, 120.13f, 119.76f, 119.43f, 119.10f, 118.70f, 118.29f,
    117.94f, 117.67f, 117.34f, 117.00f, 116.72f, 116.48f, 116.20f, 115.90f, 115.71f, 115.46f, 115.16f, 114.78f, 114.50f, 114.24f,
    113.95f, 113.69f, 113.44f, 113.24f, 113.00f, 112.76f, 112.53f, 112.28f, 112.03f, 111.77f, 111.55f, 111.28f, 111.04f, 110.80f,
    110.58f, 110.46f, 110.23f, 109.95f, 109.79f, 109.57f, 109.32f, 109.09f, 108.88f, 108.75f, 108.56f, 108.33f, 108.09f, 107.85f,
    107.71f, 107.55f, 107.33f, 107.09f, 106.93f, 106.77f, 106.59f, 106.36f, 106.16f, 106.04f, 105.87f, 105.64f, 105.51f, 105.36f,
    105.13f, 104.91f, 104.78f, 104.63f, 104.39f, 104.24f, 104.11f, 103.90f, 103.75f, 103.62f, 103.51f, 103.45f, 103.32f, 103.15f,
    102.97f, 102.81f, 102.65f, 102.51f, 102.42f, 102.21f, 102.04f, 101.96f, 101.81f, 101.72f, 101.53f, 101.29f, 101.24f, 101.13f,
    100.98f, 100.83f, 100.72f, 100.52f, 100.49f, 100.27f, 100.09f, 99.99f,  99.75f,  99.60f,  99.53f,  99.50f,  99.46f,  99.26f,
    99.07f,  99.01f,  99.00f,  98.80f,  98.75f,  98.54f,  98.50f,  98.30f,  98.16f,  98.12f,  98.02f,  97.90f};

// Replays a logged fall, which ends as it reaches 98 C, and compares the time left with the real one.
template <size_t N> void replay(const float (&temps)[N]) {
    FallEstimate e(5000);
    int estimates = 0;
    for (size_t i = 0; i + 1 < N; i++) {
        e.add(static_cast<uint32_t>(i) * 5000, temps[i]);
        const int32_t left = e.secondsToAlone(98.0f);
        if (left == FallEstimate::UNKNOWN)
            continue;
        estimates++;
        const float real = static_cast<float>((N - 1 - i) * 5);
        const float slack = std::fmax(20.0f, 0.45f * real);
        char where[80];
        snprintf(where, sizeof(where), "at %.2f C: %ld s, really %.0f s", temps[i], static_cast<long>(left), real);
        TEST_ASSERT_FLOAT_WITHIN_MESSAGE(slack, real, static_cast<float>(left), where);
    }
    TEST_ASSERT_GREATER_THAN(static_cast<int>(N) * 2 / 3, estimates); // known over most of the fall
}

void test_the_time_to_the_limit_matches_the_logged_falls() {
    replay(AFTER_20_S_OF_STEAM);
    replay(AFTER_A_MILK_DRINK);
    replay(AFTER_A_SECOND_MILK_DRINK);
}

void test_the_time_to_the_limit_is_zero_below_it_and_unknown_early() {
    FallEstimate e(5000);
    for (int i = 0; i < FallEstimate::MIN_SAMPLES; i++) {
        TEST_ASSERT_EQUAL_INT32(-1, e.secondsToAlone(98.0f));
        e.add(static_cast<uint32_t>(i) * 5000, 110.0f - static_cast<float>(i));
    }
    TEST_ASSERT_GREATER_THAN(0, e.secondsToAlone(98.0f));
    TEST_ASSERT_EQUAL_INT32(0, e.secondsToAlone(105.0f));
}

void test_no_time_for_a_boiler_that_holds_or_heats() {
    FallEstimate e(5000);
    for (uint32_t ms = 0; ms <= 60000; ms += 5000)
        e.add(ms, 155.0f);
    TEST_ASSERT_EQUAL_INT32(-1, e.secondsToAlone(98.0f));
    e.add(65000, 158.0f); // heats: the readings before it are dropped
    e.add(70000, 157.0f);
    TEST_ASSERT_EQUAL_INT32(-1, e.secondsToAlone(98.0f));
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
    RUN_TEST(test_the_time_to_the_limit_matches_the_logged_falls);
    RUN_TEST(test_the_time_to_the_limit_is_zero_below_it_and_unknown_early);
    RUN_TEST(test_no_time_for_a_boiler_that_holds_or_heats);
    return UNITY_END();
}
