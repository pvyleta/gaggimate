// Unit tests: the heater runaway check (fork/stm32/lib/runtime/src/HeaterRiseGuard.h; T-77, and
// faults-and-watchdog.md 7). While the heater runs hard with no water drawn and the reading below boiling, the reading must
// rise 3 C within the window, or the heater stops. The window comes from the boiler's step response that the PID autotune
// measured (windowMsFor()), 45 s without one. The first part drives the decision with hand-made samples, the second the
// window. The last runs it against a model of the machine's boiler in normal use (heat-up, shots, hot water, steam, autotune,
// setpoint steps), where it must never trip, and in the failures it is for, where it must. Host-side, no FreeRTOS or Arduino
// runtime: pio test -e native -f fork/test_heater_rise_guard.

#include <unity.h>

#include <cmath>
#include <cstdint>
#include <initializer_list>

#include <HeaterRiseGuard.h>
#include <ThermocoupleFilter.h>

using heater_rise_guard::Guard;
using heater_rise_guard::kCeilingC;
using heater_rise_guard::kDefaultWindowMs;
using heater_rise_guard::kHighOutputPercent;
using heater_rise_guard::kMaxWindowMs;
using heater_rise_guard::kMinRiseC;
using heater_rise_guard::kMinWindowMs;
using heater_rise_guard::Sample;
using heater_rise_guard::windowInForceMs;
using heater_rise_guard::windowMsFor;

namespace {

constexpr uint32_t kPollMs = 250; // the controller's loop task, single boiler

Sample hard(uint32_t nowMs, float temperatureC) {
    Sample s{};
    s.nowMs = nowMs;
    s.temperatureC = temperatureC;
    s.outputPercent = 100.0f;
    s.heaterOn = true;
    s.waterDrawn = false;
    return s;
}

// Feeds `s` every poll from `fromMs` up to and including `toMs`; returns the first time that trips, or UINT32_MAX.
uint32_t feedFlat(Guard &guard, Sample s, uint32_t fromMs, uint32_t toMs) {
    for (uint32_t t = fromMs;; t += kPollMs) {
        s.nowMs = t;
        if (guard.update(s))
            return t;
        if (t >= toMs)
            return UINT32_MAX;
    }
}

} // namespace

void setUp() {}
void tearDown() {}

// ---- The decision ----

void test_a_reading_stuck_at_30_c_under_full_output_trips_when_the_window_ends() {
    Guard guard;
    const uint32_t trip = feedFlat(guard, hard(0, 30.0f), 0, 60000);
    TEST_ASSERT_EQUAL_UINT32(kDefaultWindowMs, trip); // not one poll earlier
    TEST_ASSERT_EQUAL_FLOAT(30.0f, guard.windowStartC());
    TEST_ASSERT_EQUAL_FLOAT(30.0f, guard.windowLowestC());
}

void test_a_rise_of_3_c_in_each_window_never_trips() {
    Guard guard;
    float temperature = 25.0f;
    for (uint32_t t = 0; temperature < kCeilingC + 1.0f; t += kPollMs) { // 3 C every 25 s, from 25 C to past the ceiling
        TEST_ASSERT_FALSE(guard.update(hard(t, temperature)));
        temperature += kMinRiseC / (25000.0f / kPollMs);
    }
}

void test_a_rise_just_short_of_3_c_trips() {
    Guard guard;
    float temperature = 25.0f;
    uint32_t trip = UINT32_MAX;
    for (uint32_t t = 0; t <= 60000 && trip == UINT32_MAX; t += kPollMs) {
        if (guard.update(hard(t, temperature)))
            trip = t;
        temperature += 2.9f / (kDefaultWindowMs / kPollMs);
    }
    TEST_ASSERT_EQUAL_UINT32(kDefaultWindowMs, trip);
}

void test_the_rise_counts_from_the_lowest_reading() {
    // Right after a shot the reading can go on falling for a while, then climbs. Here it falls 5 C in 25 s and is 3 C above
    // its lowest at 28 s; counted from the window's start (85 C) the 3 C would come only at 33 s, past the window.
    Guard guard;
    float temperature = 85.0f;
    for (uint32_t t = 0; t <= 60000; t += kPollMs) {
        TEST_ASSERT_FALSE(guard.update(hard(t, temperature)));
        if (t < 25000)
            temperature -= 0.05f;
        else
            temperature += 0.25f; // 1 C/s
    }
}

void test_a_falling_reading_trips() {
    // A thermocouple that came off a hot boiler cools while the heater runs: a fall is no excuse.
    Guard guard;
    float temperature = 94.0f;
    uint32_t trip = UINT32_MAX;
    for (uint32_t t = 0; t <= 60000 && trip == UINT32_MAX; t += kPollMs) {
        if (guard.update(hard(t, temperature)))
            trip = t;
        temperature -= 0.1f;
    }
    TEST_ASSERT_EQUAL_UINT32(kDefaultWindowMs, trip);
    TEST_ASSERT_EQUAL_FLOAT(94.0f, guard.windowStartC());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 76.0f, guard.windowLowestC()); // 94 C less 0.1 C a poll for 45 s
}

void test_a_heater_that_is_off_never_trips_though_its_output_is_stale() {
    // Heater::loop() leaves the output at its last value when the setpoint goes to 0 (Standby).
    Guard guard;
    Sample s = hard(0, 30.0f);
    s.heaterOn = false;
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, feedFlat(guard, s, 0, 600000));
}

void test_an_autotune_counts_as_heating() {
    // The autotune runs with setpoint 0, so the controller passes heaterOn for it; a stuck reading trips as in Brew.
    Guard guard;
    Sample s = hard(0, 30.0f);
    s.heaterOn = true;
    TEST_ASSERT_EQUAL_UINT32(kDefaultWindowMs, feedFlat(guard, s, 0, 60000));
}

void test_water_drawn_holds_it_off() {
    Guard guard;
    Sample s = hard(0, 60.0f);
    s.waterDrawn = true;
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, feedFlat(guard, s, 0, 600000));
}

void test_any_sample_that_does_not_hold_starts_the_window_again() {
    Guard guard;
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, feedFlat(guard, hard(0, 60.0f), 0, kDefaultWindowMs - kPollMs));
    Sample pump = hard(kDefaultWindowMs, 60.0f);
    pump.waterDrawn = true;
    TEST_ASSERT_FALSE(guard.update(pump));
    TEST_ASSERT_EQUAL_UINT32(0, guard.windowAgeMs(kDefaultWindowMs));
    // A new window from the next sample on: it trips a full window later, not at once.
    const uint32_t restart = kDefaultWindowMs + kPollMs;
    TEST_ASSERT_EQUAL_UINT32(restart + kDefaultWindowMs, feedFlat(guard, hard(restart, 60.0f), restart, restart + 60000));
}

void test_at_and_above_the_ceiling_it_is_off() {
    // Steaming: with the steam valve open the boiler settles above boiling at full output, flat or falling.
    Guard guard;
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, feedFlat(guard, hard(0, kCeilingC), 0, 600000));
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, feedFlat(guard, hard(0, 120.0f), 0, 600000));
    TEST_ASSERT_EQUAL_UINT32(kDefaultWindowMs, feedFlat(guard, hard(0, kCeilingC - 0.25f), 0, 60000));
}

void test_below_80_percent_output_it_is_off() {
    Guard guard;
    Sample s = hard(0, 40.0f);
    s.outputPercent = kHighOutputPercent - 0.1f;
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, feedFlat(guard, s, 0, 600000));
    s.outputPercent = kHighOutputPercent;
    TEST_ASSERT_EQUAL_UINT32(kDefaultWindowMs, feedFlat(guard, s, 0, 60000));
}

void test_a_sensor_in_error_is_left_to_the_read_error_cut_off() {
    // Max31855Thermocouple::read() returns 0 in error; a NaN must not arm it either.
    Guard guard;
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, feedFlat(guard, hard(0, 0.0f), 0, 600000));
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, feedFlat(guard, hard(0, -5.0f), 0, 600000));
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, feedFlat(guard, hard(0, std::nanf("")), 0, 600000));
    Sample s = hard(0, 40.0f);
    s.outputPercent = std::nanf("");
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, feedFlat(guard, s, 0, 600000));
}

void test_the_millisecond_counter_may_wrap() {
    Guard guard;
    const uint32_t start = UINT32_MAX - 10000u; // wraps 10 s into the window
    TEST_ASSERT_FALSE(guard.update(hard(start, 30.0f)));
    TEST_ASSERT_FALSE(guard.update(hard(start + kDefaultWindowMs - 1u, 30.0f)));
    TEST_ASSERT_TRUE(guard.update(hard(start + kDefaultWindowMs, 30.0f)));
}

void test_after_a_trip_it_starts_from_scratch() {
    Guard guard;
    TEST_ASSERT_EQUAL_UINT32(kDefaultWindowMs, feedFlat(guard, hard(0, 30.0f), 0, 60000));
    TEST_ASSERT_EQUAL_UINT32(0, guard.windowAgeMs(kDefaultWindowMs));
    const uint32_t next = kDefaultWindowMs + kPollMs;
    TEST_ASSERT_EQUAL_UINT32(next + kDefaultWindowMs, feedFlat(guard, hard(next, 30.0f), next, next + 60000));
}

void test_a_long_gap_with_a_rise_does_not_trip() {
    // A late poll is judged on the rise first, so a stalled loop task alone cannot trip it.
    Guard guard;
    TEST_ASSERT_FALSE(guard.update(hard(0, 30.0f)));
    TEST_ASSERT_FALSE(guard.update(hard(45000, 80.0f)));
    TEST_ASSERT_EQUAL_UINT32(0, guard.windowAgeMs(45000));
}

// ---- The window ----

void test_without_a_step_response_the_window_is_45_s() {
    TEST_ASSERT_EQUAL_UINT32(45000, kDefaultWindowMs);
    TEST_ASSERT_EQUAL_UINT32(kDefaultWindowMs, Guard().windowMs());
    // An autotune that never ran sends zeros; a broken one, anything.
    TEST_ASSERT_EQUAL_UINT32(kDefaultWindowMs, windowMsFor(0.0f, 0.0f, 0.0f));
    TEST_ASSERT_EQUAL_UINT32(kDefaultWindowMs, windowMsFor(9.0f, 4.6f, 0.0f));
    TEST_ASSERT_EQUAL_UINT32(kDefaultWindowMs, windowMsFor(0.0f, 4.6f, 1.48f));
    TEST_ASSERT_EQUAL_UINT32(kDefaultWindowMs, windowMsFor(9.0f, 0.0f, 1.48f));
    TEST_ASSERT_EQUAL_UINT32(kDefaultWindowMs, windowMsFor(-9.0f, 4.6f, 1.48f));
    TEST_ASSERT_EQUAL_UINT32(kDefaultWindowMs, windowMsFor(std::nanf(""), 4.6f, 1.48f));
    TEST_ASSERT_EQUAL_UINT32(kDefaultWindowMs, windowMsFor(9.0f, std::nanf(""), 1.48f));
    TEST_ASSERT_EQUAL_UINT32(kDefaultWindowMs, windowMsFor(9.0f, 4.6f, INFINITY));
}

void test_the_machines_autotune_gives_about_21_s() {
    // L-167: 9 s of dead time, a 4.6 s lag, 1.48 C/s. The rise term, 9 + 3 x 3 / 1.48 = 15.1 s, is below the floor
    // 1.3 x 9 + 2 x 4.6 = 20.9 s, which sets the window.
    TEST_ASSERT_UINT32_WITHIN(1, 20900, windowMsFor(9.0f, 4.6f, 1.48f));
}

void test_a_slow_boiler_gets_the_rise_term() {
    // 0.4 C/s after 12 s: 12 + 3 x 3 / 0.4 = 34.5 s, above the floor of 1.3 x 12 + 2 x 4 = 23.6 s.
    TEST_ASSERT_UINT32_WITHIN(1, 34500, windowMsFor(12.0f, 4.0f, 0.4f));
}

void test_the_window_is_clamped_to_10_to_45_s() {
    TEST_ASSERT_EQUAL_UINT32(10000, kMinWindowMs);
    TEST_ASSERT_EQUAL_UINT32(45000, kMaxWindowMs);
    // A small fast boiler: 3 s, 2 s, 3 C/s gives 6 s and a floor of 7.9 s.
    TEST_ASSERT_EQUAL_UINT32(kMinWindowMs, windowMsFor(3.0f, 2.0f, 3.0f));
    // A very slow one, or an autotune that measured the rate far too low, cannot loosen it past 45 s.
    TEST_ASSERT_EQUAL_UINT32(kMaxWindowMs, windowMsFor(20.0f, 5.0f, 0.2f));
    TEST_ASSERT_EQUAL_UINT32(kMaxWindowMs, windowMsFor(1e30f, 1e30f, 1e-30f));
    Guard guard;
    guard.setWindowMs(1000);
    TEST_ASSERT_EQUAL_UINT32(kMinWindowMs, guard.windowMs());
    guard.setWindowMs(600000);
    TEST_ASSERT_EQUAL_UINT32(kMaxWindowMs, guard.windowMs());
}

void test_a_set_window_is_the_one_that_trips() {
    Guard guard;
    guard.setWindowMs(20900);
    // The first sample at or past 20.9 s, on the 250 ms grid.
    TEST_ASSERT_EQUAL_UINT32(21000, feedFlat(guard, hard(0, 30.0f), 0, 60000));
}

void test_an_autotune_runs_under_the_longest_window() {
    TEST_ASSERT_EQUAL_UINT32(kMaxWindowMs, windowInForceMs(true, kMinWindowMs));
    TEST_ASSERT_EQUAL_UINT32(kMaxWindowMs, windowInForceMs(true, 20900));
    // Everywhere else the stored one stands.
    TEST_ASSERT_EQUAL_UINT32(kMinWindowMs, windowInForceMs(false, kMinWindowMs));
    TEST_ASSERT_EQUAL_UINT32(20900, windowInForceMs(false, 20900));
}

void test_the_stored_window_is_back_after_an_autotune() {
    // The heater goes on at full output after the autotune (Brew was chosen meanwhile) and the reading stays flat: the open
    // window is judged by the stored length from the next sample on.
    Guard guard;
    guard.setWindowMs(windowInForceMs(true, 20900));
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, feedFlat(guard, hard(0, 30.0f), 0, 30000));
    guard.setWindowMs(windowInForceMs(false, 20900));
    TEST_ASSERT_TRUE(guard.update(hard(30000 + kPollMs, 30.0f)));
}

void test_a_valve_open_without_the_pump_does_not_hold_it_off() {
    // No water flows through the boiler without the pump; the controller passes only the pump as water drawn.
    Guard guard;
    TEST_ASSERT_EQUAL_UINT32(kDefaultWindowMs, feedFlat(guard, hard(0, 60.0f), 0, 60000));
}

// ---- The machine's boiler in use ----
//
// A first-order boiler with dead time, as the autotune identified it on the machine (L-167), in two versions that bracket
// the two measurements there:
// - `measured`: the autotune's step response. At full power the reading rises 1.48 C/s after a dead time of 9 s and a
//   lag of 4.6 s; from 28.76 C it read 46.42 C 24 s after the power came on.
// - `slow`: the same shape with 0.8 C/s and 12 s of dead time, which is what it takes for the PID heat-up to need the
//   102 s measured from 44.2 to 101 C. Slower than the machine from cold, so a harder case for the check.
// Holding 101 C takes about 7 % output. The heater is 1360 W, which sets the heat the boiler holds; water drawn through it
// comes in at 20 C. With the steam valve open (no signal to the controller) it loses heat as steam above 100 C and settles
// about 20 C above boiling at full power (assumed). The PID uses the gains tuned on the machine (L-167) the way SimplePID does:
// 1 Hz, derivative on the error, clamping anti-windup. The reading goes through a quarter step of noise, the MAX31855's
// 0.25 C steps and the controller's filter, every 250 ms.

namespace {

struct Model {
    float riseAtFullPower; // C/s
    float deadTimeS;
    float lagS;
};

constexpr Model kMeasured{1.48f, 9.0f, 4.6f};
constexpr Model kSlow{0.8f, 12.0f, 4.6f};

constexpr float kDt = 0.25f;
constexpr float kAmbientC = 20.0f;
constexpr float kHeaterW = 1360.0f;
constexpr float kKp = 30.056f;
constexpr float kKi = 0.334f;
constexpr float kKd = 138.830f;
constexpr int kMostDeadSteps = 64;

struct Step {
    float setpointC = 0.0f;    // what the module sends; 0 is Standby
    float autotuneOutput = -1; // 0 to 1000 while an autotune drives the heater, else -1
    float pumpMlPerS = 0.0f;
    bool valveOpen = false;      // the brew valve
    bool steamValveOpen = false; // the manual steam knob: the controller does not see it
};

using Script = Step (*)(float t);
using Detached = float (*)(float t); // the reading of a thermocouple off the boiler, or below 0 while it is on

struct Outcome {
    bool tripped = false;
    float tripAtS = 0.0f;
    float boilerAtTripC = 0.0f;
    float longestWindowS = 0.0f; // the longest a window ran without the rise: the margin is the window minus this
    float hottestC = 0.0f;       // the boiler, which the reading follows after the dead time and the lag
    float lastReadingC = 0.0f;   // the filtered reading at the end of the run
    float reachedAtS = -1.0f;    // when the filtered reading first reached `watchC`
};

// The window the controller sets for a boiler whose autotune measured `model`.
uint32_t windowOf(const Model &model) { return windowMsFor(model.deadTimeS, model.lagS, model.riseAtFullPower); }

Outcome run(const Model &model, Script script, float startC, float seconds, Detached detached = nullptr, bool mains = true,
            float watchC = 1000.0f, uint32_t windowMs = kDefaultWindowMs) {
    const float heatCapacity = kHeaterW / model.riseAtFullPower; // J/C
    const float lossPerS = model.riseAtFullPower * 0.07f / (101.0f - kAmbientC);
    const float steamLossPerS = model.riseAtFullPower / 20.0f;
    const int deadSteps = static_cast<int>(model.deadTimeS / kDt);
    Guard guard;
    Outcome out;
    float boiler = startC;
    float pipe[kMostDeadSteps];
    for (float &p : pipe)
        p = startC;
    int pipeAt = 0;
    float lagged = startC;
    bool seeded = false;
    float filtered = 0.0f;
    float output = 0.0f; // 0 to 1000, kept while the setpoint is 0, as Heater does
    float integral = 0.0f;
    float prevError = 0.0f;
    bool pidRunning = false;
    uint32_t noise = 12345u;
    out.hottestC = boiler;
    const int steps = static_cast<int>(seconds / kDt);
    for (int i = 0; i < steps; ++i) {
        const float t = static_cast<float>(i) * kDt;
        const Step step = script(t);

        // The thermocouple and the controller's filter, every 250 ms.
        float raw = lagged;
        if (detached != nullptr && detached(t) >= 0.0f)
            raw = detached(t);
        noise = noise * 1664525u + 1013904223u;
        raw += (static_cast<float>(noise >> 16) / 65535.0f - 0.5f) * 0.25f;
        raw = std::round(raw * 4.0f) / 4.0f;
        filtered = thermocouple_filter::step(filtered, raw, seeded);
        out.lastReadingC = filtered;
        if (out.reachedAtS < 0.0f && filtered >= watchC)
            out.reachedAtS = t;

        // The heater: an autotune's fixed output, or the PID once a second while the setpoint is above 0.
        const bool autotune = step.autotuneOutput >= 0.0f;
        const bool heaterOn = autotune || step.setpointC > 0.0f;
        if (autotune) {
            output = step.autotuneOutput;
            pidRunning = false;
        } else if (step.setpointC > 0.0f && i % 4 == 0) {
            const float error = step.setpointC - filtered;
            if (!pidRunning) {
                integral = 0.0f;
                prevError = error;
                pidRunning = true;
            }
            integral += error;
            float sum = kKp * error + kKi * integral + kKd * (error - prevError);
            if ((sum > 1000.0f && error > 0.0f) || (sum < 0.0f && error < 0.0f)) {
                integral -= error;
                sum = kKp * error + kKi * integral + kKd * (error - prevError);
            }
            prevError = error;
            output = std::fmin(1000.0f, std::fmax(0.0f, sum));
        } else if (step.setpointC <= 0.0f) {
            pidRunning = false;
        }

        // What the controller feeds the guard; `windowMs` is the stored window.
        guard.setWindowMs(windowInForceMs(autotune, windowMs));
        Sample s{};
        s.nowMs = static_cast<uint32_t>(i) * kPollMs;
        s.temperatureC = filtered;
        s.outputPercent = output / 10.0f;
        s.heaterOn = heaterOn;
        s.waterDrawn = step.pumpMlPerS > 0.0f;
        const float age = static_cast<float>(guard.windowAgeMs(s.nowMs)) / 1000.0f;
        if (age > out.longestWindowS)
            out.longestWindowS = age;
        if (!out.tripped && guard.update(s)) {
            out.tripped = true;
            out.tripAtS = t;
            out.boilerAtTripC = boiler;
        }

        // The boiler.
        const float power = heaterOn && mains ? output / 1000.0f : 0.0f;
        float rate = model.riseAtFullPower * power - lossPerS * (boiler - kAmbientC) -
                     step.pumpMlPerS * 4.18f * (boiler - kAmbientC) / heatCapacity;
        if (step.steamValveOpen && boiler > 100.0f)
            rate -= steamLossPerS * (boiler - 100.0f);
        boiler += rate * kDt;
        if (boiler > out.hottestC)
            out.hottestC = boiler;
        const float delayed = pipe[pipeAt];
        pipe[pipeAt] = boiler;
        pipeAt = (pipeAt + 1) % deadSteps;
        lagged += (delayed - lagged) * kDt / model.lagS;
    }
    return out;
}

Step brew(float) {
    Step s;
    s.setpointC = 101.0f; // 93 C shown plus the temperature offset of 8 (L-167)
    return s;
}

Step brewThenFlush(float t) {
    Step s = brew(t);
    if (t >= 300.0f && t < 360.0f) { // a 60 s flush with the group open: about 6 ml/s
        s.pumpMlPerS = 6.0f;
        s.valveOpen = true;
    }
    return s;
}

Step brewThenLongShot(float t) {
    Step s = brew(t);
    if (t >= 300.0f && t < 420.0f) { // a 2-minute shot at 2 ml/s
        s.pumpMlPerS = 2.0f;
        s.valveOpen = true;
    }
    return s;
}

Step backToBackShots(float t) {
    Step s = brew(t);
    const float inCycle = std::fmod(t, 90.0f);
    if (t >= 300.0f && inCycle < 35.0f) { // 35 s shots every 90 s
        s.pumpMlPerS = 4.0f;
        s.valveOpen = true;
    }
    return s;
}

Step hotWater(float t) {
    Step s;
    s.setpointC = 88.0f; // Water mode: 80 C shown plus 8
    if (t >= 300.0f && t < 400.0f)
        s.pumpMlPerS = 4.0f; // the pump runs, the brew valve stays shut, water leaves through the steam wand
    return s;
}

Step steam(float t) {
    Step s = brew(t);
    if (t >= 200.0f)
        s.setpointC = 153.0f; // 145 C shown plus 8
    if (t >= 400.0f && t < 580.0f)
        s.steamValveOpen = true; // 3 minutes of steaming, knob open, no pump
    if (t >= 700.0f)
        s.setpointC = 101.0f; // back to Brew: the heater is off while the boiler cools
    return s;
}

Step steamFromCold(float t) {
    Step s;
    s.setpointC = 153.0f;
    if (t >= 300.0f && t < 480.0f)
        s.steamValveOpen = true;
    return s;
}

Step autotuneFromCold(float t) {
    Step s;
    // Heater::loopAutotune(): output 0 while the baseline fills (6 samples), then full until the inflection; the tune in L-167
    // ran 30 cycles. Run it to the 125 C limit instead, the longest it can go.
    if (t < 6.0f)
        s.autotuneOutput = 0.0f;
    else if (t < 70.0f)
        s.autotuneOutput = 1000.0f;
    return s;
}

Step autotuneHot(float t) {
    Step s = brew(t);
    if (t >= 300.0f && t < 306.0f)
        s.autotuneOutput = 0.0f;
    else if (t >= 306.0f && t < 330.0f)
        s.autotuneOutput = 1000.0f;
    return s;
}

Step setpointSteps(float t) {
    Step s;
    s.setpointC = 95.0f;
    if (t >= 300.0f)
        s.setpointC = 110.0f; // a step up across the ceiling
    if (t >= 500.0f)
        s.setpointC = 90.0f; // a step down: the heater stops while the boiler cools
    if (t >= 800.0f)
        s.setpointC = 93.0f; // a small step up from below
    return s;
}

Step standbyToBrew(float t) {
    Step s;
    if (t >= 120.0f)
        s.setpointC = 101.0f;
    if (t >= 400.0f && t < 500.0f)
        s.setpointC = 0.0f; // Standby with the output left at its last value
    return s;
}

float stuckAt30(float) { return 30.0f; }

float offTheBoilerAt300s(float t) {
    if (t < 300.0f)
        return -1.0f;
    return 30.0f + 71.0f * std::exp(-(t - 300.0f) / 20.0f); // cools from 101 C towards the warm air inside the case
}

float roomTemperature(float) { return 22.0f; }

// In normal use no window may run past these. The measured model's own window is 20.9 s and the slow model's 24.8 s.
constexpr float kMostWindowMeasuredS = 16.0f;
constexpr float kMostWindowSlowS = 21.0f;

// Each model with the window its own autotune gives. The slow model also with the measured model's window: the machine's
// autotune measured 1.48 C/s, but its PID heat-up needed the time of 0.8 C/s, so the slow model run with the autotune's
// window is the hardest case for a false trip on this machine.
void assertNeverTrips(Script script, float startC, float seconds) {
    const Outcome measured = run(kMeasured, script, startC, seconds, nullptr, true, 1000.0f, windowOf(kMeasured));
    TEST_ASSERT_FALSE(measured.tripped);
    TEST_ASSERT_TRUE(measured.longestWindowS <= kMostWindowMeasuredS);
    const Outcome slow = run(kSlow, script, startC, seconds, nullptr, true, 1000.0f, windowOf(kSlow));
    TEST_ASSERT_FALSE(slow.tripped);
    TEST_ASSERT_TRUE(slow.longestWindowS <= kMostWindowSlowS);
    TEST_ASSERT_FALSE(run(kSlow, script, startC, seconds, nullptr, true, 1000.0f, windowOf(kMeasured)).tripped);
}

} // namespace

void test_the_measured_model_matches_the_autotune() {
    // L-167: from 28.76 C, full power 6 s in, 46.42 C at the end 30 s in.
    const Outcome o = run(kMeasured, autotuneFromCold, 28.76f, 30.0f);
    TEST_ASSERT_FLOAT_WITHIN(4.0f, 46.42f, o.lastReadingC);
}

void test_the_slow_model_matches_the_heat_up() {
    // L-167: 44.2 to 101 C in 102 s in Brew with the tuned gains.
    const Outcome slow = run(kSlow, brew, 44.2f, 300.0f, nullptr, true, 101.0f);
    TEST_ASSERT_FLOAT_WITHIN(10.0f, 102.0f, slow.reachedAtS);
    const Outcome measured = run(kMeasured, brew, 44.2f, 300.0f, nullptr, true, 101.0f);
    TEST_ASSERT_TRUE(measured.reachedAtS > 0.0f && measured.reachedAtS < slow.reachedAtS); // the machine lies in between
}

void test_the_first_heat_up_from_cold_does_not_trip() {
    assertNeverTrips(brew, 20.0f, 600.0f);
    assertNeverTrips(brew, 5.0f, 600.0f); // a cold kitchen
}

void test_a_long_flush_and_the_recovery_after_it_do_not_trip() { assertNeverTrips(brewThenFlush, 20.0f, 700.0f); }

void test_a_long_shot_does_not_trip() { assertNeverTrips(brewThenLongShot, 20.0f, 700.0f); }

void test_shots_back_to_back_do_not_trip() { assertNeverTrips(backToBackShots, 20.0f, 900.0f); }

void test_hot_water_does_not_trip() { assertNeverTrips(hotWater, 20.0f, 700.0f); }

void test_steaming_does_not_trip() {
    assertNeverTrips(steam, 20.0f, 900.0f);
    TEST_ASSERT_TRUE(run(kSlow, steam, 20.0f, 900.0f).hottestC > 150.0f); // the models do reach steam temperature
}

void test_steaming_from_a_cold_start_does_not_trip() { assertNeverTrips(steamFromCold, 20.0f, 700.0f); }

void test_an_autotune_does_not_trip() {
    assertNeverTrips(autotuneFromCold, 28.76f, 200.0f);
    TEST_ASSERT_TRUE(run(kSlow, autotuneFromCold, 28.76f, 200.0f).hottestC > 70.0f); // full power for over a minute
    assertNeverTrips(autotuneHot, 20.0f, 500.0f);
}

void test_an_autotune_under_a_stored_10_s_window_does_not_trip() {
    // The window an autotune on a boiler still heating used to leave behind (#429). A cold heat-up trips on it, so only a
    // new autotune can bring the machine back, and that one has to get through its own power step.
    for (const Model &model : {kMeasured, kSlow}) {
        TEST_ASSERT_TRUE(run(model, brew, 20.0f, 120.0f, nullptr, true, 1000.0f, kMinWindowMs).tripped);
        TEST_ASSERT_FALSE(run(model, autotuneFromCold, 20.0f, 200.0f, nullptr, true, 1000.0f, kMinWindowMs).tripped);
    }
}

void test_a_sensor_stuck_during_an_autotune_trips_after_45_s() {
    // The check still runs during the autotune. The power comes on 6 s in.
    const Outcome o = run(kMeasured, autotuneFromCold, 20.0f, 200.0f, stuckAt30, true, 1000.0f, kMinWindowMs);
    TEST_ASSERT_TRUE(o.tripped);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 6.0f + kDefaultWindowMs / 1000.0f, o.tripAtS);
    TEST_ASSERT_TRUE(o.boilerAtTripC < 90.0f);
}

void test_setpoint_steps_up_and_down_do_not_trip() { assertNeverTrips(setpointSteps, 20.0f, 1000.0f); }

void test_standby_and_back_with_a_stale_output_does_not_trip() { assertNeverTrips(standbyToBrew, 20.0f, 700.0f); }

void test_a_sensor_stuck_at_30_c_trips_within_the_window() {
    // The output saturates at the first PID step, so the window is the whole delay.
    const Outcome tuned = run(kMeasured, brew, 20.0f, 120.0f, stuckAt30, true, 1000.0f, windowOf(kMeasured));
    TEST_ASSERT_TRUE(tuned.tripped);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, windowOf(kMeasured) / 1000.0f, tuned.tripAtS);
    TEST_ASSERT_TRUE(tuned.boilerAtTripC < 55.0f);
    const Outcome untuned = run(kMeasured, brew, 20.0f, 120.0f, stuckAt30);
    TEST_ASSERT_TRUE(untuned.tripped);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, kDefaultWindowMs / 1000.0f, untuned.tripAtS);
    TEST_ASSERT_TRUE(untuned.boilerAtTripC < 90.0f);
}

void test_a_sensor_that_comes_off_the_hot_boiler_trips() {
    // The measured model heats fastest, so it gives the most heat before the trip.
    const Outcome tuned = run(kMeasured, brew, 20.0f, 600.0f, offTheBoilerAt300s, true, 1000.0f, windowOf(kMeasured));
    TEST_ASSERT_TRUE(tuned.tripped);
    TEST_ASSERT_TRUE(tuned.tripAtS > 300.0f);
    TEST_ASSERT_TRUE(tuned.tripAtS < 300.0f + 30.0f); // the output saturates within about 5 s, then the window
    // About 30 C past brew temperature, well short of what Steam mode takes it to on purpose (153 C).
    TEST_ASSERT_TRUE(tuned.boilerAtTripC < 140.0f);
    // Without an autotune the 45 s window lets it go about as far as Steam mode and a little past, still about 15 C short
    // of the thermal fuse (180 C).
    const Outcome untuned = run(kMeasured, brew, 20.0f, 600.0f, offTheBoilerAt300s);
    TEST_ASSERT_TRUE(untuned.tripped);
    TEST_ASSERT_TRUE(untuned.tripAtS < 300.0f + 55.0f);
    TEST_ASSERT_TRUE(untuned.boilerAtTripC < 167.0f);
}

void test_off_mains_brew_trips() {
    // The BlackPill on USB power with the machine unplugged: the heater output does nothing, so the guard trips in Brew.
    const Outcome o = run(kMeasured, brew, 22.0f, 120.0f, roomTemperature, false);
    TEST_ASSERT_TRUE(o.tripped);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, kDefaultWindowMs / 1000.0f, o.tripAtS);
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_a_reading_stuck_at_30_c_under_full_output_trips_when_the_window_ends);
    RUN_TEST(test_a_rise_of_3_c_in_each_window_never_trips);
    RUN_TEST(test_a_rise_just_short_of_3_c_trips);
    RUN_TEST(test_the_rise_counts_from_the_lowest_reading);
    RUN_TEST(test_a_falling_reading_trips);
    RUN_TEST(test_a_heater_that_is_off_never_trips_though_its_output_is_stale);
    RUN_TEST(test_an_autotune_counts_as_heating);
    RUN_TEST(test_water_drawn_holds_it_off);
    RUN_TEST(test_any_sample_that_does_not_hold_starts_the_window_again);
    RUN_TEST(test_at_and_above_the_ceiling_it_is_off);
    RUN_TEST(test_below_80_percent_output_it_is_off);
    RUN_TEST(test_a_sensor_in_error_is_left_to_the_read_error_cut_off);
    RUN_TEST(test_the_millisecond_counter_may_wrap);
    RUN_TEST(test_after_a_trip_it_starts_from_scratch);
    RUN_TEST(test_a_long_gap_with_a_rise_does_not_trip);
    RUN_TEST(test_without_a_step_response_the_window_is_45_s);
    RUN_TEST(test_the_machines_autotune_gives_about_21_s);
    RUN_TEST(test_a_slow_boiler_gets_the_rise_term);
    RUN_TEST(test_the_window_is_clamped_to_10_to_45_s);
    RUN_TEST(test_a_set_window_is_the_one_that_trips);
    RUN_TEST(test_an_autotune_runs_under_the_longest_window);
    RUN_TEST(test_the_stored_window_is_back_after_an_autotune);
    RUN_TEST(test_a_valve_open_without_the_pump_does_not_hold_it_off);
    RUN_TEST(test_the_measured_model_matches_the_autotune);
    RUN_TEST(test_the_slow_model_matches_the_heat_up);
    RUN_TEST(test_the_first_heat_up_from_cold_does_not_trip);
    RUN_TEST(test_a_long_flush_and_the_recovery_after_it_do_not_trip);
    RUN_TEST(test_a_long_shot_does_not_trip);
    RUN_TEST(test_shots_back_to_back_do_not_trip);
    RUN_TEST(test_hot_water_does_not_trip);
    RUN_TEST(test_steaming_does_not_trip);
    RUN_TEST(test_steaming_from_a_cold_start_does_not_trip);
    RUN_TEST(test_an_autotune_does_not_trip);
    RUN_TEST(test_an_autotune_under_a_stored_10_s_window_does_not_trip);
    RUN_TEST(test_a_sensor_stuck_during_an_autotune_trips_after_45_s);
    RUN_TEST(test_setpoint_steps_up_and_down_do_not_trip);
    RUN_TEST(test_standby_and_back_with_a_stale_output_does_not_trip);
    RUN_TEST(test_a_sensor_stuck_at_30_c_trips_within_the_window);
    RUN_TEST(test_a_sensor_that_comes_off_the_hot_boiler_trips);
    RUN_TEST(test_off_mains_brew_trips);
    return UNITY_END();
}
