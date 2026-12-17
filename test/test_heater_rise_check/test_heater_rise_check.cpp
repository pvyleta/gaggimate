// Unit tests: HeaterRiseCheck, the stop for a heater that runs hard while the boiler reading does not rise.
// The first part drives the decision with hand-made samples, the second the window, the last runs it against a model of a
// Gaggia Classic boiler in normal use, where it must never trip, and with a sensor off the boiler, where it must.
// Host-side, no ESP32/Arduino runtime — pio test -e native -f test_heater_rise_check.

#include <unity.h>

#include <cmath>
#include <cstdint>

#include "peripherals/HeaterRiseCheck.h"

using Sample = HeaterRiseCheck::Sample;

constexpr uint32_t POLL_MS = 250; // the controller loop, single boiler
constexpr uint32_t NEVER = UINT32_MAX;

static Sample hard(uint32_t nowMs, float temperature) {
    Sample s{};
    s.nowMs = nowMs;
    s.temperature = temperature;
    s.outputPercent = 100.0f;
    s.heaterOn = true;
    s.pumpOn = false;
    return s;
}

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
    TEST_ASSERT_EQUAL_UINT32(HeaterRiseCheck::MAX_WINDOW_MS, feedFlat(check, hard(0, 30.0f), 0, 60000));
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
        temperature += 2.9f / (HeaterRiseCheck::MAX_WINDOW_MS / POLL_MS);
    }
    TEST_ASSERT_EQUAL_UINT32(HeaterRiseCheck::MAX_WINDOW_MS, trip);
}

void test_the_rise_counts_from_the_lowest_reading() {
    // After a shot the reading can keep falling while the cold water reaches the sensor: 5 °C in 25 s here, then 1 °C/s.
    // Counted from the window's start the 3 °C would come at 33 s; from the lowest reading they come at 28 s.
    HeaterRiseCheck check;
    float temperature = 85.0f;
    for (uint32_t t = 0; t <= 60000; t += POLL_MS) {
        TEST_ASSERT_FALSE(check.update(hard(t, temperature)));
        temperature += t < 25000 ? -0.05f : 0.25f;
    }
}

void test_a_falling_reading_trips() {
    // A sensor that came off a hot boiler cools while the heater runs.
    HeaterRiseCheck check;
    float temperature = 94.0f;
    uint32_t trip = NEVER;
    for (uint32_t t = 0; t <= 60000 && trip == NEVER; t += POLL_MS) {
        if (check.update(hard(t, temperature)))
            trip = t;
        temperature -= 0.1f;
    }
    TEST_ASSERT_EQUAL_UINT32(HeaterRiseCheck::MAX_WINDOW_MS, trip);
}

void test_a_heater_that_is_off_never_trips_though_its_output_is_stale() {
    // Heater keeps its last output when the setpoint goes to 0.
    HeaterRiseCheck check;
    Sample s = hard(0, 30.0f);
    s.heaterOn = false;
    TEST_ASSERT_EQUAL_UINT32(NEVER, feedFlat(check, s, 0, 600000));
}

void test_the_pump_holds_it_off() {
    HeaterRiseCheck check;
    Sample s = hard(0, 60.0f);
    s.pumpOn = true;
    TEST_ASSERT_EQUAL_UINT32(NEVER, feedFlat(check, s, 0, 600000));
}

void test_a_sample_that_does_not_hold_starts_the_window_again() {
    HeaterRiseCheck check;
    const uint32_t window = HeaterRiseCheck::MAX_WINDOW_MS;
    TEST_ASSERT_EQUAL_UINT32(NEVER, feedFlat(check, hard(0, 60.0f), 0, window - POLL_MS));
    Sample pump = hard(window, 60.0f);
    pump.pumpOn = true;
    TEST_ASSERT_FALSE(check.update(pump));
    const uint32_t restart = window + POLL_MS;
    TEST_ASSERT_EQUAL_UINT32(restart + window, feedFlat(check, hard(restart, 60.0f), restart, restart + 60000));
}

void test_at_and_above_the_ceiling_it_is_off() {
    // Steaming: with the steam valve open the boiler can sit above boiling at full output, flat or falling.
    HeaterRiseCheck check;
    TEST_ASSERT_EQUAL_UINT32(NEVER, feedFlat(check, hard(0, HeaterRiseCheck::CEILING_C), 0, 600000));
    TEST_ASSERT_EQUAL_UINT32(NEVER, feedFlat(check, hard(0, 120.0f), 0, 600000));
    TEST_ASSERT_EQUAL_UINT32(HeaterRiseCheck::MAX_WINDOW_MS,
                             feedFlat(check, hard(0, HeaterRiseCheck::CEILING_C - 0.25f), 0, 60000));
}

void test_below_80_percent_output_it_is_off() {
    HeaterRiseCheck check;
    Sample s = hard(0, 40.0f);
    s.outputPercent = HeaterRiseCheck::HIGH_OUTPUT_PERCENT - 0.1f;
    TEST_ASSERT_EQUAL_UINT32(NEVER, feedFlat(check, s, 0, 600000));
    s.outputPercent = HeaterRiseCheck::HIGH_OUTPUT_PERCENT;
    TEST_ASSERT_EQUAL_UINT32(HeaterRiseCheck::MAX_WINDOW_MS, feedFlat(check, s, 0, 60000));
}

void test_a_sensor_in_error_is_left_to_its_own_error_window() {
    // The sensors read 0 while in error.
    HeaterRiseCheck check;
    TEST_ASSERT_EQUAL_UINT32(NEVER, feedFlat(check, hard(0, 0.0f), 0, 600000));
    TEST_ASSERT_EQUAL_UINT32(NEVER, feedFlat(check, hard(0, -5.0f), 0, 600000));
    TEST_ASSERT_EQUAL_UINT32(NEVER, feedFlat(check, hard(0, NAN), 0, 600000));
    Sample s = hard(0, 40.0f);
    s.outputPercent = NAN;
    TEST_ASSERT_EQUAL_UINT32(NEVER, feedFlat(check, s, 0, 600000));
}

void test_the_millisecond_counter_may_wrap() {
    HeaterRiseCheck check;
    const uint32_t start = UINT32_MAX - 10000u;
    TEST_ASSERT_FALSE(check.update(hard(start, 30.0f)));
    TEST_ASSERT_FALSE(check.update(hard(start + HeaterRiseCheck::MAX_WINDOW_MS - 1u, 30.0f)));
    TEST_ASSERT_TRUE(check.update(hard(start + HeaterRiseCheck::MAX_WINDOW_MS, 30.0f)));
}

void test_after_a_trip_it_starts_afresh() {
    HeaterRiseCheck check;
    const uint32_t window = HeaterRiseCheck::MAX_WINDOW_MS;
    TEST_ASSERT_EQUAL_UINT32(window, feedFlat(check, hard(0, 30.0f), 0, 60000));
    const uint32_t next = window + POLL_MS;
    TEST_ASSERT_EQUAL_UINT32(next + window, feedFlat(check, hard(next, 30.0f), next, next + 60000));
}

void test_a_late_sample_with_a_rise_does_not_trip() {
    // The rise is judged before the time, so a stalled loop alone cannot trip it.
    HeaterRiseCheck check;
    TEST_ASSERT_FALSE(check.update(hard(0, 30.0f)));
    TEST_ASSERT_FALSE(check.update(hard(HeaterRiseCheck::MAX_WINDOW_MS, 80.0f)));
}

// ---- The window ----

void test_without_a_step_response_the_window_is_the_longest() {
    TEST_ASSERT_EQUAL_UINT32(HeaterRiseCheck::MAX_WINDOW_MS, HeaterRiseCheck().getWindowMs());
    TEST_ASSERT_EQUAL_UINT32(HeaterRiseCheck::MAX_WINDOW_MS, HeaterRiseCheck::windowMsFor(0.0f, 0.0f, 0.0f));
    TEST_ASSERT_EQUAL_UINT32(HeaterRiseCheck::MAX_WINDOW_MS, HeaterRiseCheck::windowMsFor(9.0f, 4.6f, 0.0f));
    TEST_ASSERT_EQUAL_UINT32(HeaterRiseCheck::MAX_WINDOW_MS, HeaterRiseCheck::windowMsFor(0.0f, 4.6f, 1.48f));
    TEST_ASSERT_EQUAL_UINT32(HeaterRiseCheck::MAX_WINDOW_MS, HeaterRiseCheck::windowMsFor(9.0f, 0.0f, 1.48f));
    TEST_ASSERT_EQUAL_UINT32(HeaterRiseCheck::MAX_WINDOW_MS, HeaterRiseCheck::windowMsFor(-9.0f, 4.6f, 1.48f));
    TEST_ASSERT_EQUAL_UINT32(HeaterRiseCheck::MAX_WINDOW_MS, HeaterRiseCheck::windowMsFor(NAN, 4.6f, 1.48f));
    TEST_ASSERT_EQUAL_UINT32(HeaterRiseCheck::MAX_WINDOW_MS, HeaterRiseCheck::windowMsFor(9.0f, 4.6f, INFINITY));
}

void test_a_gaggia_classic_autotune_gives_about_21_s() {
    // 9 s dead time, 4.6 s lag, 1.48 °C/s: the rise term (9 + 3 x 3 / 1.48 = 15.1 s) is below the floor
    // (1.3 x 9 + 2 x 4.6 = 20.9 s), which sets the window.
    TEST_ASSERT_UINT32_WITHIN(1, 20900, HeaterRiseCheck::windowMsFor(9.0f, 4.6f, 1.48f));
}

void test_a_slow_boiler_gets_the_rise_term() {
    // 12 + 3 x 3 / 0.4 = 34.5 s, above the floor of 1.3 x 12 + 2 x 4 = 23.6 s.
    TEST_ASSERT_UINT32_WITHIN(1, 34500, HeaterRiseCheck::windowMsFor(12.0f, 4.0f, 0.4f));
}

void test_the_window_is_clamped() {
    TEST_ASSERT_EQUAL_UINT32(HeaterRiseCheck::MIN_WINDOW_MS, HeaterRiseCheck::windowMsFor(3.0f, 2.0f, 3.0f));
    TEST_ASSERT_EQUAL_UINT32(HeaterRiseCheck::MAX_WINDOW_MS, HeaterRiseCheck::windowMsFor(20.0f, 5.0f, 0.2f));
    TEST_ASSERT_EQUAL_UINT32(HeaterRiseCheck::MAX_WINDOW_MS, HeaterRiseCheck::windowMsFor(1e30f, 1e30f, 1e-30f));
    HeaterRiseCheck check;
    check.setWindowMs(1000);
    TEST_ASSERT_EQUAL_UINT32(HeaterRiseCheck::MIN_WINDOW_MS, check.getWindowMs());
    check.setWindowMs(600000);
    TEST_ASSERT_EQUAL_UINT32(HeaterRiseCheck::MAX_WINDOW_MS, check.getWindowMs());
}

void test_a_set_window_is_the_one_that_trips() {
    HeaterRiseCheck check;
    check.setWindowMs(20900);
    TEST_ASSERT_EQUAL_UINT32(21000, feedFlat(check, hard(0, 30.0f), 0, 60000)); // the first poll at or past 20.9 s
}

// ---- A Gaggia Classic boiler in use ----
//
// A first-order boiler with dead time, in two versions that bracket what was measured on one machine:
// - `measured`: its autotune's step response, 1.48 °C/s at full power after 9 s of dead time and a 4.6 s lag.
// - `slow`: 0.8 °C/s after 12 s, which matches its PID heat-up from 44 to 101 °C in 102 s. Slower than the machine from
//   cold, so a harder case for the check.
// Holding 101 °C takes about 7 % of the 1360 W heater; water drawn through the boiler comes in at 20 °C. With the steam
// valve open (which the controller does not see) the boiler loses heat as steam above 100 °C. The PID runs at 1 Hz with
// that machine's autotuned gains, the way SimplePID does. The reading goes through noise, the MAX31855's 0.25 °C steps and
// the controller's filter every 250 ms.

namespace {

struct Model {
    float rate; // °C/s at full power
    float deadTimeS;
    float lagS;
};

constexpr Model MEASURED{1.48f, 9.0f, 4.6f};
constexpr Model SLOW{0.8f, 12.0f, 4.6f};

constexpr float DT = 0.25f;
constexpr float AMBIENT_C = 20.0f;
constexpr float HEATER_W = 1360.0f;
constexpr float KP = 30.056f;
constexpr float KI = 0.334f;
constexpr float KD = 138.830f;
constexpr int MOST_DEAD_STEPS = 64;
constexpr float BREW_C = 101.0f; // the boiler setpoint for 93 °C in the cup with this machine's offset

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
    float hottest = 0.0f;
    float lastReading = 0.0f;
    float reachedAtS = -1.0f; // when the filtered reading first reached `watch`
};

uint32_t windowOf(const Model &m) { return HeaterRiseCheck::windowMsFor(m.deadTimeS, m.lagS, m.rate); }

Outcome run(const Model &model, Script script, float startC, float seconds, uint32_t windowMs, Detached detached = nullptr,
            float watch = 1000.0f) {
    const float heatCapacity = HEATER_W / model.rate; // J/°C
    const float lossPerS = model.rate * 0.07f / (BREW_C - AMBIENT_C);
    const float steamLossPerS = model.rate / 20.0f;
    const int deadSteps = static_cast<int>(model.deadTimeS / DT);
    HeaterRiseCheck check;
    check.setWindowMs(windowMs);
    Outcome out;
    float boiler = startC;
    float pipe[MOST_DEAD_STEPS];
    for (float &p : pipe)
        p = startC;
    int pipeAt = 0;
    float lagged = startC;
    float filtered = 0.0f; // Max31855Thermocouple starts its filter at 0
    float output = 0.0f;   // 0 to 1000, kept while the setpoint is 0, as Heater does
    float integral = 0.0f;
    float prevError = 0.0f;
    bool pidRunning = false;
    uint32_t noise = 12345u;
    out.hottest = boiler;
    const int steps = static_cast<int>(seconds / DT);
    for (int i = 0; i < steps; ++i) {
        const float t = static_cast<float>(i) * DT;
        const Step step = script(t);

        float raw = lagged;
        if (detached != nullptr && detached(t) >= 0.0f)
            raw = detached(t);
        noise = noise * 1664525u + 1013904223u;
        raw += (static_cast<float>(noise >> 16) / 65535.0f - 0.5f) * 0.25f;
        raw = std::round(raw * 4.0f) / 4.0f;
        filtered = 0.2f * raw + 0.8f * filtered;
        out.lastReading = filtered;
        if (out.reachedAtS < 0.0f && filtered >= watch)
            out.reachedAtS = t;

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
            float sum = KP * error + KI * integral + KD * (error - prevError);
            if ((sum > 1000.0f && error > 0.0f) || (sum < 0.0f && error < 0.0f)) {
                integral -= error;
                sum = KP * error + KI * integral + KD * (error - prevError);
            }
            prevError = error;
            output = std::fmin(1000.0f, std::fmax(0.0f, sum));
        } else if (step.setpoint <= 0.0f) {
            pidRunning = false;
        }

        Sample s{};
        s.nowMs = static_cast<uint32_t>(i) * POLL_MS;
        s.temperature = filtered;
        s.outputPercent = output / 10.0f;
        s.heaterOn = heaterOn;
        s.pumpOn = step.pumpMlPerS > 0.0f;
        if (!out.tripped && check.update(s)) {
            out.tripped = true;
            out.tripAtS = t;
            out.boilerAtTrip = boiler;
        }

        const float power = heaterOn ? output / 1000.0f : 0.0f;
        float rate =
            model.rate * power - lossPerS * (boiler - AMBIENT_C) - step.pumpMlPerS * 4.18f * (boiler - AMBIENT_C) / heatCapacity;
        if (step.steamValveOpen && boiler > 100.0f)
            rate -= steamLossPerS * (boiler - 100.0f);
        boiler += rate * DT;
        out.hottest = std::fmax(out.hottest, boiler);
        const float delayed = pipe[pipeAt];
        pipe[pipeAt] = boiler;
        pipeAt = (pipeAt + 1) % deadSteps;
        lagged += (delayed - lagged) * DT / model.lagS;
    }
    return out;
}

Step brew(float) {
    Step s;
    s.setpoint = BREW_C;
    return s;
}

Step brewThenFlush(float t) {
    Step s = brew(t);
    if (t >= 300.0f && t < 360.0f)
        s.pumpMlPerS = 6.0f; // a 60 s flush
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
    Step s;
    s.setpoint = 88.0f;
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
        s.setpoint = BREW_C; // back to brew: the heater is off while the boiler cools
    return s;
}

Step steamFromCold(float t) {
    Step s;
    s.setpoint = 153.0f;
    if (t >= 300.0f && t < 480.0f)
        s.steamValveOpen = true;
    return s;
}

Step autotuneFromCold(float t) {
    // Heater::loopAutotune(): output 0 while the baseline fills, then full power; run to the 125 °C abort, the longest it
    // can go.
    Step s;
    if (t < 6.0f)
        s.autotuneOutput = 0.0f;
    else if (t < 70.0f)
        s.autotuneOutput = 1000.0f;
    return s;
}

Step setpointSteps(float t) {
    Step s;
    s.setpoint = 95.0f;
    if (t >= 300.0f)
        s.setpoint = 110.0f; // across the ceiling
    if (t >= 500.0f)
        s.setpoint = 90.0f; // down: the heater stops while the boiler cools
    if (t >= 800.0f)
        s.setpoint = 93.0f;
    return s;
}

Step standbyAndBack(float t) {
    Step s;
    if (t >= 120.0f)
        s.setpoint = BREW_C;
    if (t >= 400.0f && t < 500.0f)
        s.setpoint = 0.0f; // standby, with the output left at its last value
    return s;
}

float stuckAt30(float) { return 30.0f; }

float offTheBoilerAt300s(float t) {
    if (t < 300.0f)
        return -1.0f;
    return 30.0f + 71.0f * std::exp(-(t - 300.0f) / 20.0f); // cools from 101 °C towards the air inside the case
}

// Each model with the window its own autotune gives and with the default window; the slow model also with the measured
// model's window, the hardest case for a false trip: that machine's autotune measured 1.48 °C/s, but its PID heat-up took
// as long as 0.8 °C/s would.
void assertNeverTrips(Script script, float startC, float seconds) {
    TEST_ASSERT_FALSE(run(MEASURED, script, startC, seconds, windowOf(MEASURED)).tripped);
    TEST_ASSERT_FALSE(run(SLOW, script, startC, seconds, windowOf(SLOW)).tripped);
    TEST_ASSERT_FALSE(run(SLOW, script, startC, seconds, windowOf(MEASURED)).tripped);
    TEST_ASSERT_FALSE(run(SLOW, script, startC, seconds, HeaterRiseCheck::MAX_WINDOW_MS).tripped);
}

} // namespace

void test_the_measured_model_matches_its_autotune() {
    // From 28.76 °C, full power 6 s in, the machine read 46.42 °C at 30 s.
    TEST_ASSERT_FLOAT_WITHIN(4.0f, 46.42f, run(MEASURED, autotuneFromCold, 28.76f, 30.0f, NEVER).lastReading);
}

void test_the_slow_model_matches_the_heat_up() {
    const Outcome slow = run(SLOW, brew, 44.2f, 300.0f, NEVER, nullptr, BREW_C);
    TEST_ASSERT_FLOAT_WITHIN(10.0f, 102.0f, slow.reachedAtS);
}

void test_a_heat_up_from_cold_does_not_trip() {
    assertNeverTrips(brew, 20.0f, 600.0f);
    assertNeverTrips(brew, 5.0f, 600.0f);
}

void test_a_long_flush_does_not_trip() { assertNeverTrips(brewThenFlush, 20.0f, 700.0f); }

void test_a_long_shot_does_not_trip() { assertNeverTrips(brewThenLongShot, 20.0f, 700.0f); }

void test_shots_back_to_back_do_not_trip() { assertNeverTrips(backToBackShots, 20.0f, 900.0f); }

void test_hot_water_does_not_trip() { assertNeverTrips(hotWater, 20.0f, 700.0f); }

void test_steaming_does_not_trip() {
    assertNeverTrips(steam, 20.0f, 900.0f);
    assertNeverTrips(steamFromCold, 20.0f, 700.0f);
    TEST_ASSERT_TRUE(run(SLOW, steam, 20.0f, 900.0f, NEVER).hottest > 150.0f);
}

void test_an_autotune_does_not_trip() { assertNeverTrips(autotuneFromCold, 28.76f, 200.0f); }

void test_setpoint_steps_do_not_trip() { assertNeverTrips(setpointSteps, 20.0f, 1000.0f); }

void test_standby_and_back_does_not_trip() { assertNeverTrips(standbyAndBack, 20.0f, 700.0f); }

void test_a_sensor_stuck_at_30_c_trips_one_window_in() {
    // The window opens once the filter, which starts at 0, has climbed to the stuck reading, a few seconds after boot.
    const float tunedS = windowOf(MEASURED) / 1000.0f;
    const Outcome tuned = run(MEASURED, brew, 20.0f, 120.0f, windowOf(MEASURED), stuckAt30);
    TEST_ASSERT_TRUE(tuned.tripped);
    TEST_ASSERT_TRUE(tuned.tripAtS >= tunedS && tuned.tripAtS < tunedS + 5.0f);
    const float untunedS = HeaterRiseCheck::MAX_WINDOW_MS / 1000.0f;
    const Outcome untuned = run(MEASURED, brew, 20.0f, 120.0f, HeaterRiseCheck::MAX_WINDOW_MS, stuckAt30);
    TEST_ASSERT_TRUE(untuned.tripped);
    TEST_ASSERT_TRUE(untuned.tripAtS >= untunedS && untuned.tripAtS < untunedS + 5.0f);
}

void test_a_sensor_that_comes_off_the_hot_boiler_trips() {
    // The measured model heats fastest, so it overheats the most before the trip.
    const Outcome tuned = run(MEASURED, brew, 20.0f, 600.0f, windowOf(MEASURED), offTheBoilerAt300s);
    TEST_ASSERT_TRUE(tuned.tripped);
    TEST_ASSERT_TRUE(tuned.tripAtS > 300.0f && tuned.tripAtS < 330.0f);
    TEST_ASSERT_TRUE(tuned.boilerAtTrip < 140.0f);
    const Outcome untuned = run(MEASURED, brew, 20.0f, 600.0f, HeaterRiseCheck::MAX_WINDOW_MS, offTheBoilerAt300s);
    TEST_ASSERT_TRUE(untuned.tripped);
    TEST_ASSERT_TRUE(untuned.tripAtS < 355.0f);
    TEST_ASSERT_TRUE(untuned.boilerAtTrip < 167.0f);
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_a_flat_reading_under_full_output_trips_when_the_window_ends);
    RUN_TEST(test_a_rise_of_3_c_in_each_window_never_trips);
    RUN_TEST(test_a_rise_just_short_of_3_c_trips);
    RUN_TEST(test_the_rise_counts_from_the_lowest_reading);
    RUN_TEST(test_a_falling_reading_trips);
    RUN_TEST(test_a_heater_that_is_off_never_trips_though_its_output_is_stale);
    RUN_TEST(test_the_pump_holds_it_off);
    RUN_TEST(test_a_sample_that_does_not_hold_starts_the_window_again);
    RUN_TEST(test_at_and_above_the_ceiling_it_is_off);
    RUN_TEST(test_below_80_percent_output_it_is_off);
    RUN_TEST(test_a_sensor_in_error_is_left_to_its_own_error_window);
    RUN_TEST(test_the_millisecond_counter_may_wrap);
    RUN_TEST(test_after_a_trip_it_starts_afresh);
    RUN_TEST(test_a_late_sample_with_a_rise_does_not_trip);
    RUN_TEST(test_without_a_step_response_the_window_is_the_longest);
    RUN_TEST(test_a_gaggia_classic_autotune_gives_about_21_s);
    RUN_TEST(test_a_slow_boiler_gets_the_rise_term);
    RUN_TEST(test_the_window_is_clamped);
    RUN_TEST(test_a_set_window_is_the_one_that_trips);
    RUN_TEST(test_the_measured_model_matches_its_autotune);
    RUN_TEST(test_the_slow_model_matches_the_heat_up);
    RUN_TEST(test_a_heat_up_from_cold_does_not_trip);
    RUN_TEST(test_a_long_flush_does_not_trip);
    RUN_TEST(test_a_long_shot_does_not_trip);
    RUN_TEST(test_shots_back_to_back_do_not_trip);
    RUN_TEST(test_hot_water_does_not_trip);
    RUN_TEST(test_steaming_does_not_trip);
    RUN_TEST(test_an_autotune_does_not_trip);
    RUN_TEST(test_setpoint_steps_do_not_trip);
    RUN_TEST(test_standby_and_back_does_not_trip);
    RUN_TEST(test_a_sensor_stuck_at_30_c_trips_one_window_in);
    RUN_TEST(test_a_sensor_that_comes_off_the_hot_boiler_trips);
    return UNITY_END();
}
