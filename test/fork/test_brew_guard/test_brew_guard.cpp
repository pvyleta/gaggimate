// Pins BrewGuard: which boiler temperatures hold a shot, which ask first, and when a run of cold water through the boiler
// ends (fork/display/BrewGuard.h, #470).
#include <unity.h>

#include <BrewGuard.h>

#include <cstdio>
#include <initializer_list>

using namespace brew_guard;

void setUp() {}
void tearDown() {}

namespace {

constexpr float TARGET = 93.0f;
constexpr uint32_t STEP_MS = 100;

// Runs a cooling whose reading falls `rate` C/s from `from`; returns how it ended, with the time in `atMs`.
template <class Temp>
Result run(Cooling &c, uint32_t t0, Temp temp, uint32_t &atMs, uint32_t tankLowFromMs = UINT32_MAX, float target = TARGET) {
    c.start(t0, temp(0), target);
    for (uint32_t ms = STEP_MS; ms <= (COOLING_MAX_S + 30) * 1000UL; ms += STEP_MS) {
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
    // 64 C at 4 C/s less the 5 C still to come, and half a second there.
    TEST_ASSERT_UINT32_WITHIN(200, 15250, at);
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

// The owner's boiler from the start of a cooling, a reading a second (BENCH 2026-12-26, #524). The steam valve was opened
// slowly: the first water came after 11 s, and the reading had fallen 1.7 C when the cooling ended as stalled at 20 s. The
// rest is without water.
constexpr float OPENED_SLOWLY[] = {106.02f, 105.82f, 105.78f, 105.71f, 105.61f, 105.55f, 105.52f, 105.36f, 105.29f, 105.27f,
                                   105.07f, 104.95f, 104.83f, 104.78f, 104.76f, 104.76f, 104.68f, 104.57f, 104.48f, 104.34f,
                                   104.34f, 104.13f, 103.93f, 103.77f, 103.52f, 103.27f, 103.06f, 102.88f, 102.76f, 102.61f,
                                   102.50f, 102.35f, 102.29f, 102.14f, 101.97f, 101.79f, 101.62f, 101.40f, 101.19f, 100.96f};

void test_a_steam_valve_opened_slowly_is_no_stall() {
    Cooling c;
    c.start(0, OPENED_SLOWLY[0], TARGET);
    uint32_t ms = 0;
    for (const float shown : OPENED_SLOWLY) {
        TEST_ASSERT_EQUAL(Result::None, c.update(ms, shown, false));
        ms += 1000;
    }
}

// The last 6 s with water of two coolings at 3 ml/s, a reading every half second, and the lowest reading after them (BENCH
// 2026-12-26, #499).
constexpr float FROM_101[] = {95.2f,  95.14f, 94.92f, 94.54f, 94.36f, 94.29f, 94.05f,
                              93.67f, 93.58f, 93.24f, 93.13f, 92.89f, 92.59f};
constexpr float FROM_144[] = {99.78f, 99.02f, 98.91f, 98.16f, 98.05f, 97.27f, 97.14f,
                              96.36f, 96.2f,  95.36f, 95.13f, 94.56f, 94.4f};

template <size_t N> float lowestForecast(const float (&temps)[N]) {
    Cooling c;
    c.start(0, 120.0f, 60.0f); // a target it does not reach
    for (size_t i = 0; i < N; i++)
        c.update(static_cast<uint32_t>(i) * 500, temps[i], false);
    return temps[N - 1] - c.fallToCome();
}

void test_the_fall_to_come_matches_the_logged_coolings() {
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 88.8f, lowestForecast(FROM_101));
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 88.8f, lowestForecast(FROM_144));
}

void test_a_steep_fall_does_not_end_it_where_cooling_is_still_offered() {
    const auto steep = [](uint32_t ms) { return 157.0f - 0.001f * static_cast<float>(ms); };
    for (const float target : {80.0f, TARGET, 94.0f, 96.0f, 100.0f}) {
        Cooling c;
        uint32_t at = 0;
        TEST_ASSERT_EQUAL(Result::Cooled, run(c, 0, steep, at, UINT32_MAX, target));
        TEST_ASSERT_FALSE(coolingUseful(steep(at), target));
    }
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
                      run(c, UINT32_MAX - 30000, [](uint32_t ms) { return 157.0f - 0.0003f * static_cast<float>(ms); }, at));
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
    // 32 C less the 5 C still to come, at 4 C/s, are 7 s; the fall is taken to slow down.
    TEST_ASSERT_INT32_WITHIN(3, 8, c.secondsLeft(8000));
}

// A boiler cooled in a loop with Cooling: water and metal, read through a sensor that trails them. The constants are fitted
// to the one cooling logged on the machine (2026-12-25, #499), so this compares ways to cool; its numbers are rough.
struct Boiler {
    static constexpr float DT = 0.1f;
    static constexpr float OPEN_ML_S = 5.6f; // through the open wand at 1 bar, from 7.9 at 2 bar
    static constexpr int DELAY = 66;         // steps
    float water, metal, reading;
    float delayed[DELAY];
    int next = 0;

    explicit Boiler(float temp) : water(temp), metal(temp), reading(temp) {
        for (float &d : delayed)
            d = temp;
    }

    void step(float flow, float heaterPercent) {
        const float exchange = 46.1f * (metal - water);
        water += (exchange - 4.19f * flow * (water - 39.3f)) * DT / 1107.9f;
        metal += (5.0f * heaterPercent - exchange) * DT / 1859.4f;
        reading += (delayed[next] - reading) * DT / 8.8f;
        delayed[next] = water;
        next = (next + 1) % DELAY;
    }
};

struct Cooled {
    Result result;
    float seconds, ml, lowest;
};

// `pump` is what the pump gives of the flow asked for; 0 is a shut steam valve. Without `gentle` it runs at full flow until the
// reading is at the target.
Cooled cool(float from, float pump = 1.0f, bool gentle = true, float open = Boiler::OPEN_ML_S) {
    Boiler b(from);
    Cooling c;
    c.start(0, from, TARGET);
    Cooled out{Result::None, 0.0f, 0.0f, from};
    for (int i = 1; i <= 3000; i++) {
        if (out.result == Result::None) {
            const float limit = gentle ? c.flowLimit(b.reading) : 0.0f;
            const float flow = pump * (limit > 0.0f ? std::fmin(limit, open) : open);
            b.step(flow, 0.0f);
            out.ml += flow * Boiler::DT;
            if (gentle)
                out.result = c.update(static_cast<uint32_t>(i) * STEP_MS, b.reading, false);
            else if (b.reading <= TARGET)
                out.result = Result::Cooled;
            out.seconds = static_cast<float>(i) * Boiler::DT;
        } else {
            b.step(0.0f, std::fmin(100.0f, std::fmax(0.0f, 14.0f + 2.9f * (TARGET - b.reading))));
            out.lowest = std::fmin(out.lowest, b.reading);
        }
    }
    return out;
}

void test_the_boiler_model_repeats_the_logged_cooling() {
    const Cooled c = cool(105.8f, 1.0f, false, 7.9f); // logged: 27 s, 190 ml, lowest 84.7 C
    TEST_ASSERT_EQUAL(Result::Cooled, c.result);
    TEST_ASSERT_FLOAT_WITHIN(4.0f, 27.0f, c.seconds);
    TEST_ASSERT_FLOAT_WITHIN(15.0f, 190.0f, c.ml);
    TEST_ASSERT_FLOAT_WITHIN(1.5f, 84.7f, c.lowest);
}

void test_a_cooling_ends_close_to_the_target() {
    for (const float from : {100.0f, 106.0f, 118.0f}) {
        const Cooled c = cool(from);
        TEST_ASSERT_EQUAL(Result::Cooled, c.result);
        TEST_ASSERT_LESS_THAN_FLOAT(75.0f, c.seconds);
        TEST_ASSERT_FLOAT_WITHIN(2.0f, TARGET, c.lowest);
    }
}

void test_from_steam_it_reaches_the_target_within_the_limit() {
    const Cooled c = cool(155.0f);
    TEST_ASSERT_EQUAL(Result::Cooled, c.result);
    TEST_ASSERT_LESS_THAN_FLOAT(COOLING_MAX_S, c.seconds);
    TEST_ASSERT_FLOAT_WITHIN(2.0f, TARGET, c.lowest);
}

// The pump gave what was asked within 4 % at 1 bar and about 2 ml/s (BENCH 2026-12-25, #494).
void test_the_taper_is_no_stall_when_the_pump_gives_less_or_more() {
    for (const float from : {99.0f, 103.0f, 106.0f, 112.0f, 118.0f, 130.0f, 155.0f})
        for (const float pump : {0.85f, 1.0f, 1.5f})
            TEST_ASSERT_NOT_EQUAL(Result::Stalled, cool(from, pump).result);
    // At half it may end early, but where a shot may start.
    for (const float from : {99.0f, 106.0f, 118.0f})
        TEST_ASSERT_LESS_THAN_FLOAT(BREW_MAX_C, cool(from, 0.5f).lowest);
}

void test_a_shut_steam_valve_still_ends_it_in_the_taper() {
    const Cooled c = cool(100.0f, 0.0f);
    TEST_ASSERT_EQUAL(Result::Stalled, c.result);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 0.001f * STALL_MS, c.seconds);
}

void test_the_flow_falls_with_the_distance() {
    Cooling c;
    c.start(0, 118.0f, TARGET);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, c.flowLimit(TARGET + TAPER_C)); // no limit but the pressure
    float last = TAPER_FULL_ML_S;
    for (float above = TAPER_C - 0.1f; above > -2.0f; above -= 0.1f) {
        const float flow = c.flowLimit(TARGET + above);
        TEST_ASSERT_TRUE(flow <= last && flow >= TAPER_MIN_ML_S);
        last = flow;
    }
    TEST_ASSERT_EQUAL_FLOAT(TAPER_MIN_ML_S, last);
    TEST_ASSERT_EQUAL_FLOAT(TAPER_MIN_ML_S, c.flowLimit(0.0f)); // no reading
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

// The web UI's cooling below 50 C, a reading every 5 s from its start; the water stopped at 143 s (BENCH 2026-12-31, #689).
constexpr float TO_COLD[] = {90.9f, 90.3f, 89.3f, 88.3f, 86.3f, 84.2f, 81.8f, 79.4f, 77.4f, 74.8f, 72.9f, 70.6f,
                             68.8f, 66.6f, 64.6f, 63.1f, 61.5f, 60.0f, 58.3f, 56.6f, 55.7f, 54.1f, 52.9f, 51.9f,
                             50.5f, 49.6f, 48.4f, 47.5f, 46.9f, 45.7f, 44.9f, 44.4f, 44.0f, 43.6f, 43.3f};

Result coolToCold(Cooling &c, uint32_t stuckFromMs, uint32_t &atMs) {
    c.start(0, TO_COLD[0], TARGET, true);
    for (uint32_t ms = STEP_MS; ms <= (COOLING_MAX_S + 30) * 1000UL; ms += STEP_MS) {
        const uint32_t t = ms < stuckFromMs ? ms : stuckFromMs;
        const float shown = TO_COLD[t / 5000];
        TEST_ASSERT_EQUAL_FLOAT(0.0f, c.flowLimit(shown)); // full flow to the end
        const Result r = c.update(ms, shown, false);
        if (r != Result::None) {
            atMs = ms;
            return r;
        }
    }
    return Result::None;
}

void test_a_cooling_to_cold_ends_at_48_and_not_before() {
    Cooling c;
    uint32_t at = 0;
    TEST_ASSERT_EQUAL(Result::Cooled, coolToCold(c, 170000, at));
    TEST_ASSERT_UINT32_WITHIN(200, 135000 + COOLED_FOR_MS, at); // the first reading at or below it
    TEST_ASSERT_EQUAL_FLOAT(COLD_C, c.goalTemp());
    c.start(200000, 110.0f, TARGET); // the next one ends at the brew temperature again
    TEST_ASSERT_EQUAL_FLOAT(TARGET, c.goalTemp());
}

void test_a_cooling_to_cold_that_stops_falling_is_a_stall() {
    Cooling c;
    uint32_t at = 0;
    TEST_ASSERT_EQUAL(Result::Stalled, coolToCold(c, 60000, at)); // at 68.8 C, where a shot could start
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(60000 + STALL_MS, at);
}

void test_a_slow_end_below_the_limit_is_cooled() {
    Cooling c;
    uint32_t at = 0;
    // Too slow for the forecast to reach the target: it falls for 65 s, then rests at 97 C until the stall time is over.
    TEST_ASSERT_EQUAL(Result::Cooled, run(c, 0, [](uint32_t ms) { return std::fmax(97.0f, 110.0f - 0.0002f * ms); }, at));
    TEST_ASSERT_GREATER_THAN_UINT32(65000 + STALL_MS / 2, at);
}

void test_a_boiler_below_the_limit_that_never_fell_is_a_stall() {
    Cooling c;
    uint32_t at = 0;
    TEST_ASSERT_EQUAL(Result::Stalled, run(c, 0, [](uint32_t) { return 97.5f; }, at));
    TEST_ASSERT_EQUAL_UINT32(STALL_MS, at);
}

// The same falls as a cooling with the steam valve shut: from about 105 C it ends as stalled. A hotter boiler loses more heat
// to the room, and there the time limit ends it.
void test_a_logged_fall_without_water_is_a_stall_from_105() {
    uint32_t at = 0;
    Cooling c;
    TEST_ASSERT_EQUAL(Result::Stalled, run(c, 0, [](uint32_t ms) { return AFTER_20_S_OF_STEAM[20 + ms / 5000]; }, at));
    TEST_ASSERT_EQUAL_UINT32(STALL_MS, at);
}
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
    RUN_TEST(test_the_fall_to_come_matches_the_logged_coolings);
    RUN_TEST(test_a_steep_fall_does_not_end_it_where_cooling_is_still_offered);
    RUN_TEST(test_a_low_tank_ends_it_at_once);
    RUN_TEST(test_it_never_runs_longer_than_its_limit);
    RUN_TEST(test_a_stop_by_hand_is_its_result_and_an_end_by_itself_keeps_its_own);
    RUN_TEST(test_the_time_left_while_cooling);
    RUN_TEST(test_a_steam_valve_opened_slowly_is_no_stall);
    RUN_TEST(test_the_boiler_model_repeats_the_logged_cooling);
    RUN_TEST(test_a_cooling_ends_close_to_the_target);
    RUN_TEST(test_from_steam_it_reaches_the_target_within_the_limit);
    RUN_TEST(test_the_taper_is_no_stall_when_the_pump_gives_less_or_more);
    RUN_TEST(test_a_shut_steam_valve_still_ends_it_in_the_taper);
    RUN_TEST(test_the_flow_falls_with_the_distance);
    RUN_TEST(test_a_cooling_to_cold_ends_at_48_and_not_before);
    RUN_TEST(test_a_cooling_to_cold_that_stops_falling_is_a_stall);
    RUN_TEST(test_a_slow_end_below_the_limit_is_cooled);
    RUN_TEST(test_a_boiler_below_the_limit_that_never_fell_is_a_stall);
    RUN_TEST(test_a_logged_fall_without_water_is_a_stall_from_105);
    RUN_TEST(test_the_time_to_the_limit_matches_the_logged_falls);
    RUN_TEST(test_the_time_to_the_limit_is_zero_below_it_and_unknown_early);
    RUN_TEST(test_no_time_for_a_boiler_that_holds_or_heats);
    return UNITY_END();
}
