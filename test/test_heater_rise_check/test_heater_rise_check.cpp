// HeaterRiseCheck: the decision on hand-made samples, the window formula, and a boiler model run with the PID gains of the
// built-in machine profiles, where normal use must never trip and a sensor off the boiler must.

#include <unity.h>

#include <cmath>
#include <cstdint>
#include <initializer_list>

#include "peripherals/HeaterRiseCheck.h"

using Sample = HeaterRiseCheck::Sample;

constexpr uint32_t POLL_MS = 250; // the controller loop, single boiler
constexpr uint32_t NEVER = UINT32_MAX;
constexpr uint32_t WINDOW = HeaterRiseCheck::MAX_WINDOW_MS;

static Sample hard(uint32_t nowMs, float temperature) { return Sample{nowMs, temperature, 100.0f, false}; }

// Feeds `s` every poll from `fromMs` to `toMs`; returns the first time it trips, or NEVER.
static uint32_t feedFlat(HeaterRiseCheck &check, Sample s, uint32_t fromMs, uint32_t toMs) {
    for (uint32_t t = fromMs; t <= toMs; t += POLL_MS) {
        s.nowMs = t;
        if (check.update(s))
            return t;
    }
    return NEVER;
}

void setUp() {}
void tearDown() {}

// ---- The decision ----

void test_a_flat_reading_under_full_output_trips_when_the_window_ends() {
    HeaterRiseCheck check;
    TEST_ASSERT_EQUAL_UINT32(WINDOW, feedFlat(check, hard(0, 30.0f), 0, 60000));
    TEST_ASSERT_EQUAL_FLOAT(30.0f, check.getLowestTemperature());
}

void test_a_rise_of_3_c_in_each_window_never_trips() {
    HeaterRiseCheck check;
    float temperature = 25.0f;
    for (uint32_t t = 0; temperature < HeaterRiseCheck::CEILING_C + 1.0f; t += POLL_MS) { // 3 °C every 40 s
        TEST_ASSERT_FALSE(check.update(hard(t, temperature)));
        temperature += HeaterRiseCheck::MIN_RISE_C / (40000.0f / POLL_MS);
    }
}

void test_a_rise_just_short_of_3_c_trips() {
    HeaterRiseCheck check;
    float temperature = 25.0f;
    uint32_t trip = NEVER;
    for (uint32_t t = 0; t <= 60000 && trip == NEVER; t += POLL_MS) {
        if (check.update(hard(t, temperature)))
            trip = t;
        temperature += 2.9f / (WINDOW / POLL_MS);
    }
    TEST_ASSERT_EQUAL_UINT32(WINDOW, trip);
}

void test_the_rise_counts_from_the_lowest_reading() {
    // 5 °C down in 25 s, then 1 °C/s up: 3 °C above the start would come at 33 s, 3 °C above the lowest comes at 28 s.
    HeaterRiseCheck check;
    float temperature = 85.0f;
    for (uint32_t t = 0; t <= 60000; t += POLL_MS) {
        TEST_ASSERT_FALSE(check.update(hard(t, temperature)));
        temperature += t < 25000 ? -0.05f : 0.25f;
    }
}

void test_the_pump_holds_it_off() {
    HeaterRiseCheck check;
    Sample s = hard(0, 60.0f);
    s.pumpOn = true;
    TEST_ASSERT_EQUAL_UINT32(NEVER, feedFlat(check, s, 0, 600000));
}

void test_a_sample_that_does_not_hold_starts_the_window_again() {
    HeaterRiseCheck check;
    TEST_ASSERT_EQUAL_UINT32(NEVER, feedFlat(check, hard(0, 60.0f), 0, WINDOW - POLL_MS));
    Sample pump = hard(WINDOW, 60.0f);
    pump.pumpOn = true;
    TEST_ASSERT_FALSE(check.update(pump));
    const uint32_t restart = WINDOW + POLL_MS;
    TEST_ASSERT_EQUAL_UINT32(restart + WINDOW, feedFlat(check, hard(restart, 60.0f), restart, restart + 60000));
}

void test_at_and_above_the_ceiling_it_is_off() {
    HeaterRiseCheck check;
    TEST_ASSERT_EQUAL_UINT32(NEVER, feedFlat(check, hard(0, HeaterRiseCheck::CEILING_C), 0, 600000));
    TEST_ASSERT_EQUAL_UINT32(WINDOW, feedFlat(check, hard(0, HeaterRiseCheck::CEILING_C - 0.25f), 0, 60000));
}

void test_below_80_percent_output_it_is_off() {
    HeaterRiseCheck check;
    Sample s = hard(0, 40.0f);
    s.outputPercent = HeaterRiseCheck::HIGH_OUTPUT_PERCENT - 0.1f;
    TEST_ASSERT_EQUAL_UINT32(NEVER, feedFlat(check, s, 0, 600000));
    s.outputPercent = HeaterRiseCheck::HIGH_OUTPUT_PERCENT;
    TEST_ASSERT_EQUAL_UINT32(WINDOW, feedFlat(check, s, 0, 60000));
}

void test_a_sensor_in_error_is_left_to_its_own_error_window() {
    HeaterRiseCheck check;
    TEST_ASSERT_EQUAL_UINT32(NEVER, feedFlat(check, hard(0, 0.0f), 0, 600000));
    TEST_ASSERT_EQUAL_UINT32(NEVER, feedFlat(check, hard(0, NAN), 0, 600000));
    Sample s = hard(0, 40.0f);
    s.outputPercent = NAN;
    TEST_ASSERT_EQUAL_UINT32(NEVER, feedFlat(check, s, 0, 600000));
}

void test_the_millisecond_counter_may_wrap() {
    HeaterRiseCheck check;
    const uint32_t start = UINT32_MAX - 10000u;
    TEST_ASSERT_FALSE(check.update(hard(start, 30.0f)));
    TEST_ASSERT_FALSE(check.update(hard(start + WINDOW - 1u, 30.0f)));
    TEST_ASSERT_TRUE(check.update(hard(start + WINDOW, 30.0f)));
}

void test_after_a_trip_it_starts_afresh() {
    HeaterRiseCheck check;
    TEST_ASSERT_EQUAL_UINT32(WINDOW, feedFlat(check, hard(0, 30.0f), 0, 60000));
    const uint32_t next = WINDOW + POLL_MS;
    TEST_ASSERT_EQUAL_UINT32(next + WINDOW, feedFlat(check, hard(next, 30.0f), next, next + 60000));
}

void test_switched_off_it_never_trips_and_back_on_it_starts_afresh() {
    HeaterRiseCheck check;
    TEST_ASSERT_EQUAL_UINT32(NEVER, feedFlat(check, hard(0, 30.0f), 0, WINDOW - POLL_MS));
    check.setEnabled(false);
    TEST_ASSERT_EQUAL_UINT32(NEVER, feedFlat(check, hard(WINDOW, 30.0f), WINDOW, 600000));
    check.setEnabled(true);
    const uint32_t back = 600000;
    TEST_ASSERT_EQUAL_UINT32(back + WINDOW, feedFlat(check, hard(back, 30.0f), back, back + 60000));
}

void test_a_late_sample_with_a_rise_does_not_trip() {
    // The rise is judged before the time, so a stalled loop alone cannot trip it.
    HeaterRiseCheck check;
    TEST_ASSERT_FALSE(check.update(hard(0, 30.0f)));
    TEST_ASSERT_FALSE(check.update(hard(WINDOW, 80.0f)));
}

// ---- The window ----

void test_without_a_step_response_the_window_is_the_longest() {
    TEST_ASSERT_EQUAL_UINT32(WINDOW, HeaterRiseCheck().getWindowMs());
    TEST_ASSERT_EQUAL_UINT32(WINDOW, HeaterRiseCheck::windowMsFor(0.0f, 0.0f, 0.0f));
    TEST_ASSERT_EQUAL_UINT32(WINDOW, HeaterRiseCheck::windowMsFor(9.0f, 4.6f, 0.0f));
    TEST_ASSERT_EQUAL_UINT32(WINDOW, HeaterRiseCheck::windowMsFor(-9.0f, 4.6f, 1.48f));
    TEST_ASSERT_EQUAL_UINT32(WINDOW, HeaterRiseCheck::windowMsFor(NAN, 4.6f, 1.48f));
    TEST_ASSERT_EQUAL_UINT32(WINDOW, HeaterRiseCheck::windowMsFor(9.0f, 4.6f, INFINITY));
}

void test_a_fast_boiler_gets_the_floor() {
    // 9 + 3 x 3 / 1.48 = 15.1 s is below 1.6 x 9 + 2 x 4.6 = 23.6 s.
    TEST_ASSERT_UINT32_WITHIN(1, 23600, HeaterRiseCheck::windowMsFor(9.0f, 4.6f, 1.48f));
}

void test_a_slow_boiler_gets_the_rise_term() {
    // 12 + 3 x 3 / 0.4 = 34.5 s is above 1.6 x 12 + 2 x 4 = 27.2 s.
    TEST_ASSERT_UINT32_WITHIN(1, 34500, HeaterRiseCheck::windowMsFor(12.0f, 4.0f, 0.4f));
}

void test_the_window_is_clamped() {
    TEST_ASSERT_EQUAL_UINT32(HeaterRiseCheck::MIN_WINDOW_MS, HeaterRiseCheck::windowMsFor(3.0f, 2.0f, 3.0f));
    TEST_ASSERT_EQUAL_UINT32(WINDOW, HeaterRiseCheck::windowMsFor(20.0f, 5.0f, 0.2f));
    TEST_ASSERT_EQUAL_UINT32(WINDOW, HeaterRiseCheck::windowMsFor(1e30f, 1e30f, 1e-30f));
}

// ---- A boiler in use ----
//
// Evidence that the thresholds and the window leave room in normal use with the gains upstream ships, and that a sensor
// off the boiler trips. Not a model of any one machine: a first-order boiler with dead time and lag, the PID run at 1 Hz
// the way SimplePID does, and the reading passed through noise, 0.25 °C steps and the controller's filter.
//
// Two boilers, both a 1360 W single boiler that holds brew temperature on 7 % of its power:
// - FAST: 1.48 °C/s at full power after 9 s of dead time and a 4.6 s lag, an autotune's step response on a Gaggia Classic.
// - SLOW: 0.8 °C/s after 12 s. Run also with FAST's window, it stands for a boiler whose PID heat-up is slower than its
//   autotune suggests, the least margin for a false trip.

namespace {

struct Boiler {
    float rate; // °C/s at full power
    float deadTimeS;
    float lagS;
};

constexpr Boiler FAST{1.48f, 9.0f, 4.6f};
constexpr Boiler SLOW{0.8f, 12.0f, 4.6f};

struct Gains {
    float kp, ki, kd;
};

// The brew PID gains of the built-in machine profiles; the Gaggia Classic's are also the default.
constexpr Gains GAGGIA_CLASSIC{58.397f, 1.027f, 249.055f};
constexpr Gains SILVIA{112.315f, 0.658f, 1436.887f};
constexpr Gains ECP{32.0f, 0.05f, 42.0f};
constexpr Gains DEDICA{10.0f, 0.006f, 140.0f};
constexpr Gains PROFILE_GAINS[] = {GAGGIA_CLASSIC, SILVIA, ECP, DEDICA};

constexpr float DT = 0.25f;
constexpr float AMBIENT_C = 20.0f;
constexpr float HEATER_W = 1360.0f;
constexpr int MOST_DEAD_STEPS = 64;
constexpr float BREW_C = 101.0f;

struct Step {
    float setpoint = 0.0f;     // 0 is standby
    float autotuneOutput = -1; // 0 to 1000 while an autotune drives the heater, else -1
    float pumpMlPerS = 0.0f;
    bool steamValveOpen = false;
};

using Script = Step (*)(float t);
using Detached = float (*)(float t); // the reading of a sensor off the boiler, or below 0 while it is on

struct Outcome {
    bool tripped = false;
    float tripAtS = 0.0f;
    float boilerAtTrip = 0.0f;
};

uint32_t windowOf(const Boiler &b) { return HeaterRiseCheck::windowMsFor(b.deadTimeS, b.lagS, b.rate); }

Outcome run(const Boiler &boilerModel, const Gains &gains, Script script, float startC, float seconds, uint32_t windowMs,
            Detached detached = nullptr) {
    const float heatCapacity = HEATER_W / boilerModel.rate; // J/°C
    const float lossPerS = boilerModel.rate * 0.07f / (BREW_C - AMBIENT_C);
    const float steamLossPerS = boilerModel.rate / 20.0f;
    const int deadSteps = static_cast<int>(boilerModel.deadTimeS / DT);
    HeaterRiseCheck check;
    check.setWindowMs(windowMs);
    Outcome out;
    float boiler = startC;
    float pipe[MOST_DEAD_STEPS];
    for (float &p : pipe)
        p = startC;
    int pipeAt = 0;
    float lagged = startC;
    float filtered = 0.0f; // the thermocouple's filter starts at 0
    float output = 0.0f;   // 0 to 1000
    float integral = 0.0f;
    float prevError = 0.0f;
    bool pidRunning = false;
    uint32_t noise = 12345u;
    for (int i = 0; i < static_cast<int>(seconds / DT); ++i) {
        const float t = static_cast<float>(i) * DT;
        const Step step = script(t);

        float raw = lagged;
        if (detached != nullptr && detached(t) >= 0.0f)
            raw = detached(t);
        noise = noise * 1664525u + 1013904223u;
        raw += (static_cast<float>(noise >> 16) / 65535.0f - 0.5f) * 0.25f;
        raw = std::round(raw * 4.0f) / 4.0f;
        filtered = 0.2f * raw + 0.8f * filtered;

        const bool autotune = step.autotuneOutput >= 0.0f;
        const bool heaterOn = autotune || step.setpoint > 0.0f;
        if (autotune) {
            output = step.autotuneOutput;
            pidRunning = false;
        } else if (step.setpoint > 0.0f && i % 4 == 0) {
            const float error = step.setpoint - filtered;
            if (!pidRunning) {
                integral = 0.0f;
                prevError = error;
                pidRunning = true;
            }
            integral += error;
            float sum = gains.kp * error + gains.ki * integral + gains.kd * (error - prevError);
            if ((sum > 1000.0f && error > 0.0f) || (sum < 0.0f && error < 0.0f)) {
                integral -= error;
                sum = gains.kp * error + gains.ki * integral + gains.kd * (error - prevError);
            }
            prevError = error;
            output = std::fmin(1000.0f, std::fmax(0.0f, sum));
        } else if (step.setpoint <= 0.0f) {
            pidRunning = false;
        }
        const float power = heaterOn ? output / 1000.0f : 0.0f;

        const Sample s{static_cast<uint32_t>(i) * POLL_MS, filtered, power * 100.0f, step.pumpMlPerS > 0.0f};
        if (!out.tripped && check.update(s)) {
            out.tripped = true;
            out.tripAtS = t;
            out.boilerAtTrip = boiler;
        }

        float rate = boilerModel.rate * power - lossPerS * (boiler - AMBIENT_C) -
                     step.pumpMlPerS * 4.18f * (boiler - AMBIENT_C) / heatCapacity;
        if (step.steamValveOpen && boiler > 100.0f)
            rate -= steamLossPerS * (boiler - 100.0f);
        boiler += rate * DT;
        const float delayed = pipe[pipeAt];
        pipe[pipeAt] = boiler;
        pipeAt = (pipeAt + 1) % deadSteps;
        lagged += (delayed - lagged) * DT / boilerModel.lagS;
    }
    return out;
}

Step brew(float) { return Step{BREW_C}; }

Step brewThenFlush(float t) {
    Step s = brew(t);
    if (t >= 300.0f && t < 360.0f)
        s.pumpMlPerS = 6.0f;
    return s;
}

Step brewThenLongShot(float t) {
    Step s = brew(t);
    if (t >= 300.0f && t < 420.0f)
        s.pumpMlPerS = 2.0f;
    return s;
}

Step backToBackShots(float t) {
    Step s = brew(t);
    if (t >= 300.0f && std::fmod(t, 90.0f) < 35.0f)
        s.pumpMlPerS = 4.0f;
    return s;
}

Step hotWater(float t) {
    Step s{88.0f};
    if (t >= 300.0f && t < 400.0f)
        s.pumpMlPerS = 4.0f;
    return s;
}

Step steam(float t) {
    Step s = brew(t);
    if (t >= 200.0f)
        s.setpoint = 153.0f;
    if (t >= 400.0f && t < 580.0f)
        s.steamValveOpen = true;
    if (t >= 700.0f)
        s.setpoint = BREW_C; // the heater is off while the boiler cools back down
    return s;
}

Step autotuneFromCold(float t) {
    // Heater::loopAutotune(): output 0 while the baseline fills, then full power up to the 125 °C abort.
    Step s;
    s.autotuneOutput = t < 6.0f ? 0.0f : (t < 70.0f ? 1000.0f : -1.0f);
    return s;
}

Step setpointSteps(float t) {
    if (t >= 800.0f)
        return Step{93.0f};
    if (t >= 500.0f)
        return Step{90.0f};
    return Step{t >= 300.0f ? 110.0f : 95.0f};
}

Step standbyAndBack(float t) {
    if (t >= 120.0f && (t < 400.0f || t >= 500.0f))
        return brew(t);
    return Step{};
}

float stuckAt30(float) { return 30.0f; }

float offTheBoilerAt300s(float t) {
    if (t < 300.0f)
        return -1.0f;
    return 30.0f + 71.0f * std::exp(-(t - 300.0f) / 20.0f); // cools from 101 °C towards the air inside the case
}

struct Scenario {
    const char *name;
    Script script;
    float startC;
    float seconds;
};

constexpr Scenario NORMAL_USE[] = {
    {"heat-up from 20 °C", brew, 20.0f, 600.0f},
    {"heat-up from 5 °C", brew, 5.0f, 600.0f},
    {"60 s flush", brewThenFlush, 20.0f, 700.0f},
    {"120 s shot", brewThenLongShot, 20.0f, 700.0f},
    {"back-to-back shots", backToBackShots, 20.0f, 900.0f},
    {"hot water", hotWater, 20.0f, 700.0f},
    {"steam and back", steam, 20.0f, 900.0f},
    {"setpoint steps", setpointSteps, 20.0f, 1000.0f},
    {"standby and back", standbyAndBack, 20.0f, 700.0f},
};

} // namespace

void test_normal_use_never_trips() {
    for (const Gains &gains : PROFILE_GAINS) {
        for (const Scenario &sc : NORMAL_USE) {
            TEST_ASSERT_FALSE_MESSAGE(run(FAST, gains, sc.script, sc.startC, sc.seconds, windowOf(FAST)).tripped, sc.name);
            TEST_ASSERT_FALSE_MESSAGE(run(SLOW, gains, sc.script, sc.startC, sc.seconds, windowOf(SLOW)).tripped, sc.name);
            TEST_ASSERT_FALSE_MESSAGE(run(SLOW, gains, sc.script, sc.startC, sc.seconds, windowOf(FAST)).tripped, sc.name);
            TEST_ASSERT_FALSE_MESSAGE(run(SLOW, gains, sc.script, sc.startC, sc.seconds, WINDOW).tripped, sc.name);
        }
    }
}

void test_an_autotune_does_not_trip() {
    // The controller gives an autotune the longest window.
    TEST_ASSERT_FALSE(run(SLOW, GAGGIA_CLASSIC, autotuneFromCold, 28.0f, 200.0f, WINDOW).tripped);
}

void test_a_sensor_stuck_at_30_c_trips_one_window_in() {
    // The window opens once the filter, which starts at 0, has climbed to the stuck reading, a few seconds after boot.
    for (const uint32_t windowMs : {windowOf(FAST), WINDOW}) {
        const Outcome out = run(FAST, GAGGIA_CLASSIC, brew, 20.0f, 120.0f, windowMs, stuckAt30);
        TEST_ASSERT_TRUE(out.tripped);
        TEST_ASSERT_FLOAT_WITHIN(5.0f, windowMs / 1000.0f + 2.5f, out.tripAtS);
    }
}

void test_a_sensor_that_comes_off_the_hot_boiler_trips() {
    const Outcome tuned = run(FAST, GAGGIA_CLASSIC, brew, 20.0f, 600.0f, windowOf(FAST), offTheBoilerAt300s);
    TEST_ASSERT_TRUE(tuned.tripped);
    TEST_ASSERT_TRUE(tuned.tripAtS < 330.0f);
    TEST_ASSERT_TRUE(tuned.boilerAtTrip < 140.0f);
    const Outcome untuned = run(FAST, GAGGIA_CLASSIC, brew, 20.0f, 600.0f, WINDOW, offTheBoilerAt300s);
    TEST_ASSERT_TRUE(untuned.tripped);
    TEST_ASSERT_TRUE(untuned.boilerAtTrip < 167.0f);
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_a_flat_reading_under_full_output_trips_when_the_window_ends);
    RUN_TEST(test_a_rise_of_3_c_in_each_window_never_trips);
    RUN_TEST(test_a_rise_just_short_of_3_c_trips);
    RUN_TEST(test_the_rise_counts_from_the_lowest_reading);
    RUN_TEST(test_the_pump_holds_it_off);
    RUN_TEST(test_a_sample_that_does_not_hold_starts_the_window_again);
    RUN_TEST(test_at_and_above_the_ceiling_it_is_off);
    RUN_TEST(test_below_80_percent_output_it_is_off);
    RUN_TEST(test_a_sensor_in_error_is_left_to_its_own_error_window);
    RUN_TEST(test_the_millisecond_counter_may_wrap);
    RUN_TEST(test_after_a_trip_it_starts_afresh);
    RUN_TEST(test_switched_off_it_never_trips_and_back_on_it_starts_afresh);
    RUN_TEST(test_a_late_sample_with_a_rise_does_not_trip);
    RUN_TEST(test_without_a_step_response_the_window_is_the_longest);
    RUN_TEST(test_a_fast_boiler_gets_the_floor);
    RUN_TEST(test_a_slow_boiler_gets_the_rise_term);
    RUN_TEST(test_the_window_is_clamped);
    RUN_TEST(test_normal_use_never_trips);
    RUN_TEST(test_an_autotune_does_not_trip);
    RUN_TEST(test_a_sensor_stuck_at_30_c_trips_one_window_in);
    RUN_TEST(test_a_sensor_that_comes_off_the_hot_boiler_trips);
    return UNITY_END();
}
