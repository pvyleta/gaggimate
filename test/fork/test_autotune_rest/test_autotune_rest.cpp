// Unit tests: the module's wait for a resting boiler before a PID autotune (fork/display/AutotuneRest.h; #429). The first
// part drives the decision with hand-made reports. The second runs the whole chain against models of the boiler: heat or
// draw water, ask for the autotune, wait as the module does, then the real identification (lib/NayrodPID's Autotune), the
// heater-rise window that follows from it and a cold heat-up under that window.
// pio test -e native -f fork/test_autotune_rest

#include <unity.h>

#include <cmath>
#include <cstdint>
#include <vector>

#include <AutotuneRest.h>
#include <HeaterRiseGuard.h>
#include <ThermocoupleFilter.h>

#include "Autotune/Autotune.cpp"

using Step = AutotuneRest::Step;

namespace {

constexpr uint32_t REST = AutotuneRest::REST_MS;
constexpr uint32_t LIMIT = AutotuneRest::LIMIT_MS;
constexpr AutotuneRest::Request kRequest{120, 6, 1360};

void assertStep(Step expected, AutotuneRest &rest, uint32_t now) {
    AutotuneRest::Request out{};
    TEST_ASSERT_EQUAL(static_cast<int>(expected), static_cast<int>(rest.poll(now, out)));
}

} // namespace

void setUp() {}
void tearDown() {}

// ---- The decision ----

void test_nothing_starts_without_a_request() {
    AutotuneRest rest;
    rest.report(0.0f, 0.0f, 0);
    assertStep(Step::Nothing, rest, 10 * LIMIT);
    TEST_ASSERT_FALSE(rest.drop());
}

void test_a_machine_long_in_standby_starts_at_once_and_once() {
    AutotuneRest rest;
    rest.report(0.0f, 0.0f, 1000);
    rest.report(0.0f, 0.0f, 1000 + REST);
    rest.request(kRequest, 1000 + REST);
    AutotuneRest::Request out{};
    TEST_ASSERT_EQUAL(static_cast<int>(Step::Start), static_cast<int>(rest.poll(1000 + REST, out)));
    TEST_ASSERT_EQUAL(kRequest.testTime, out.testTime);
    TEST_ASSERT_EQUAL(kRequest.samples, out.samples);
    TEST_ASSERT_EQUAL(kRequest.heaterWattage, out.heaterWattage);
    assertStep(Step::Nothing, rest, 2000 + REST);
}

void test_the_rest_counts_from_the_last_heat() {
    AutotuneRest rest;
    rest.report(0.0f, 0.0f, 0);
    rest.report(7.0f, 0.0f, 5000);
    rest.request(kRequest, 5100);
    rest.report(0.0f, 0.0f, 5250);
    assertStep(Step::Nothing, rest, 5250 + REST - 1);
    assertStep(Step::Start, rest, 5250 + REST);
}

void test_a_running_pump_is_no_rest() {
    AutotuneRest rest;
    rest.report(0.0f, 40.0f, 0);
    rest.request(kRequest, 0);
    rest.report(0.0f, 0.0f, 250);
    assertStep(Step::Nothing, rest, 250 + REST - 1);
    assertStep(Step::Start, rest, 250 + REST);
}

void test_heat_during_the_wait_starts_the_rest_again() {
    AutotuneRest rest;
    rest.report(0.0f, 0.0f, 0);
    rest.request(kRequest, 0);
    rest.report(100.0f, 0.0f, 30000);
    rest.report(0.0f, 0.0f, 31000);
    assertStep(Step::Nothing, rest, REST);
    assertStep(Step::Start, rest, 31000 + REST);
}

void test_it_gives_up_when_the_rest_does_not_come() {
    AutotuneRest heating;
    heating.report(100.0f, 0.0f, 0);
    heating.request(kRequest, 0);
    assertStep(Step::Nothing, heating, LIMIT - 1);
    assertStep(Step::GiveUp, heating, LIMIT);
    heating.report(0.0f, 0.0f, LIMIT);
    assertStep(Step::Nothing, heating, LIMIT + REST); // given up for good
    TEST_ASSERT_FALSE(heating.drop());

    AutotuneRest silent; // no report ever came
    silent.request(kRequest, 0);
    assertStep(Step::GiveUp, silent, LIMIT);

    AutotuneRest broken;
    broken.report(std::nanf(""), 0.0f, 0);
    broken.request(kRequest, 0);
    assertStep(Step::GiveUp, broken, LIMIT);
}

void test_a_dropped_autotune_does_not_start() {
    AutotuneRest rest;
    rest.report(0.0f, 0.0f, 0);
    rest.request(kRequest, 0);
    TEST_ASSERT_TRUE(rest.drop());
    TEST_ASSERT_FALSE(rest.drop());
    assertStep(Step::Nothing, rest, REST);
    assertStep(Step::Nothing, rest, LIMIT);
    rest.request(kRequest, LIMIT); // the rest went on meanwhile, so a new request starts at once
    assertStep(Step::Start, rest, LIMIT);
}

void test_a_lost_link_starts_the_rest_again() {
    AutotuneRest rest;
    rest.report(0.0f, 0.0f, 0);
    rest.linkLost();
    rest.request(kRequest, REST);
    assertStep(Step::Nothing, rest, REST);
    rest.report(0.0f, 0.0f, REST + 1000);
    assertStep(Step::Nothing, rest, 2 * REST + 999);
    assertStep(Step::Start, rest, 2 * REST + 1000);
}

void test_the_millisecond_counter_may_wrap() {
    AutotuneRest rest;
    const uint32_t start = UINT32_MAX - 10000u;
    rest.report(0.0f, 0.0f, start);
    rest.request(kRequest, start);
    assertStep(Step::Nothing, rest, start + REST - 1);
    assertStep(Step::Start, rest, start + REST);
    AutotuneRest heating;
    heating.report(100.0f, 0.0f, start);
    heating.request(kRequest, start);
    assertStep(Step::Nothing, heating, start + LIMIT - 1);
    assertStep(Step::GiveUp, heating, start + LIMIT);
}

// ---- With the real autotune ----
//
// The boiler of test_heater_autotune and test_heater_rise_guard: dead time, a first-order lag and a steady rise at full
// power, read through a quarter step of noise, the MAX31855's 0.25 C steps and the controller's filter.

namespace {

struct Model {
    float rate; // C/s at full power
    float deadTimeS;
    float lagS;
};

constexpr Model kMeasured{1.48f, 9.0f, 4.6f};     // the machine's autotune
constexpr Model kSlow{0.8f, 12.0f, 4.6f};         // the machine's PID heat-up
constexpr Model kMostSluggish{1.0f, 14.0f, 8.5f}; // the machine profiles' step response, the latest sensor the fork knows

constexpr float kDt = 0.25f; // one report
constexpr float kColdC = 20.0f;

class Boiler {
  public:
    Boiler(const Model &m, float startC) : model(m), body(startC), lagged(startC), pipe(static_cast<size_t>(m.deadTimeS / kDt)) {
        for (float &p : pipe)
            p = startC;
        for (int i = 0; i < 40; ++i)
            step(0.0f, 0.0f); // settles the filter
    }

    void step(float power, float waterMlPerS) {
        noise = noise * 1664525u + 1013904223u;
        float raw = lagged + (static_cast<float>(noise >> 16) / 65535.0f - 0.5f) * 0.25f;
        raw = std::round(raw * 4.0f) / 4.0f;
        filtered = thermocouple_filter::step(filtered, raw, seeded);
        const float standingLoss = model.rate * 0.07f / 81.0f;
        const float heatCapacity = 1360.0f / model.rate; // J/C
        body += (model.rate * power - (standingLoss + waterMlPerS * 4.18f / heatCapacity) * (body - kColdC)) * kDt;
        const float delayed = pipe[at];
        pipe[at] = body;
        at = (at + 1) % pipe.size();
        lagged += (delayed - lagged) * kDt / model.lagS;
        nowMs += 250;
    }

    float reading() const { return filtered; }
    uint32_t now() const { return nowMs; }

  private:
    Model model;
    float body;
    float lagged;
    std::vector<float> pipe;
    size_t at = 0;
    bool seeded = false;
    float filtered = 0.0f;
    uint32_t noise = 12345u;
    uint32_t nowMs = 0;
};

struct Identified {
    bool ok = false;
    float delayS = 0.0f;
    uint32_t windowMs = 0;
};

// Heater::loopAutotune(): one sample a second, the heater off while the baseline fills, then at full power.
Identified identify(Boiler &boiler) {
    Autotune autotune;
    autotune.setWindowsize(kRequest.samples);
    autotune.setTimeOut(static_cast<float>(kRequest.testTime));
    autotune.reset();
    while (!autotune.isFinished() && boiler.reading() <= 125.0f) {
        const float power = autotune.maxPowerOn ? 1.0f : 0.0f;
        autotune.update(boiler.reading(), static_cast<float>(boiler.now()) / 1000.0f);
        for (int i = 0; i < 4; ++i)
            boiler.step(power, 0.0f);
    }
    Identified r;
    r.ok = autotune.isFinished() && !autotune.isTimedOut();
    r.delayS = autotune.getSystemDelay();
    r.windowMs = heater_rise_guard::windowMsFor(r.delayS, autotune.getSystemTau2(), autotune.getSystemGain());
    return r;
}

// Runs the heater (0 to 1) and the pump for `seconds`, then asks for an autotune. With `wait` the module holds it back as
// AutotuneRest says; without, it goes out at once.
Identified autotuneAfter(const Model &model, float startC, float power, float waterMlPerS, float seconds, bool wait) {
    Boiler boiler(model, startC);
    AutotuneRest rest;
    for (float t = 0.0f; t < seconds; t += kDt) {
        boiler.step(power, waterMlPerS);
        rest.report(power * 100.0f, waterMlPerS > 0.0f ? 100.0f : 0.0f, boiler.now());
    }
    if (wait) {
        rest.request(kRequest, boiler.now());
        AutotuneRest::Request out{};
        Step step;
        while ((step = rest.poll(boiler.now(), out)) == Step::Nothing) {
            boiler.step(0.0f, 0.0f);
            rest.report(0.0f, 0.0f, boiler.now());
        }
        TEST_ASSERT_EQUAL(static_cast<int>(Step::Start), static_cast<int>(step));
    }
    return identify(boiler);
}

// A heat-up from cold at full power, as the PID does it, with `windowMs` stored.
bool coldHeatUpTrips(const Model &model, uint32_t windowMs) {
    Boiler boiler(model, kColdC);
    heater_rise_guard::Guard guard;
    guard.setWindowMs(windowMs);
    while (boiler.reading() < 90.0f) {
        heater_rise_guard::Sample s{};
        s.nowMs = boiler.now();
        s.temperatureC = boiler.reading();
        s.outputPercent = 100.0f;
        s.heaterOn = true;
        if (guard.update(s))
            return true;
        boiler.step(1.0f, 0.0f);
    }
    return false;
}

constexpr Model kModels[] = {kMeasured, kSlow, kMostSluggish};
constexpr float kPreHeatS[] = {2.0f, 4.0f, 8.0f, 12.0f, 15.0f, 20.0f, 30.0f, 40.0f};

// The identification is one sample a second, so two seconds are as close as it can be expected to repeat.
void assertAsFromRest(const Model &model, const Identified &r) {
    const Identified fromRest = autotuneAfter(model, kColdC, 0.0f, 0.0f, 0.0f, false);
    TEST_ASSERT_TRUE(fromRest.ok);
    TEST_ASSERT_TRUE(fromRest.delayS >= model.deadTimeS); // it errs long from rest
    TEST_ASSERT_TRUE(r.ok);
    TEST_ASSERT_FLOAT_WITHIN(2.0f, fromRest.delayS, r.delayS);
    TEST_ASSERT_TRUE(r.delayS >= model.deadTimeS);
    TEST_ASSERT_FALSE(coldHeatUpTrips(model, r.windowMs));
}

} // namespace

void test_an_autotune_right_after_heating_measures_a_window_that_trips() {
    // Why the wait exists: without it these pre-heats leave a window that no cold heat-up gets through.
    for (const Model &model : {kMeasured, kSlow}) {
        for (const float seconds : {4.0f, 8.0f, 15.0f}) {
            const Identified r = autotuneAfter(model, kColdC, 1.0f, 0.0f, seconds, false);
            TEST_ASSERT_TRUE(r.ok);
            TEST_ASSERT_TRUE(r.delayS < model.deadTimeS);
            TEST_ASSERT_TRUE(coldHeatUpTrips(model, r.windowMs));
        }
    }
}

void test_an_autotune_after_heating_and_the_rest_measures_as_from_rest() {
    for (const Model &model : kModels) {
        for (const float seconds : kPreHeatS)
            assertAsFromRest(model, autotuneAfter(model, kColdC, 1.0f, 0.0f, seconds, true));
    }
}

// The range that AutotuneRest.h and faults-and-watchdog.md 7.5 give for this machine's boiler.
void test_the_short_dead_time_is_1_to_6_s_on_this_boiler() {
    for (const float seconds : {2.0f, 4.0f, 8.0f, 12.0f, 15.0f}) {
        const Identified r = autotuneAfter(kMeasured, kColdC, 1.0f, 0.0f, seconds, false);
        TEST_ASSERT_TRUE(r.ok);
        TEST_ASSERT_FLOAT_WITHIN(2.6f, 3.5f, r.delayS);
    }
    for (const float seconds : {20.0f, 30.0f, 40.0f}) {
        const Identified r = autotuneAfter(kMeasured, 85.0f, 0.0f, 6.0f, seconds, false);
        TEST_ASSERT_TRUE(r.ok);
        TEST_ASSERT_FLOAT_WITHIN(2.6f, 3.5f, r.delayS);
    }
}

void test_an_autotune_right_after_a_flush_measures_a_short_dead_time() {
    // Cold water with the heater off, as the web UI's "Cool the boiler" does before an autotune: the reading stops falling
    // during the power step, which looks like the reaction.
    for (const Model &model : {kMeasured, kSlow}) {
        const Identified r = autotuneAfter(model, 85.0f, 0.0f, 6.0f, 30.0f, false);
        TEST_ASSERT_TRUE(r.ok);
        TEST_ASSERT_TRUE(r.delayS < model.deadTimeS);
    }
}

void test_an_autotune_after_a_flush_and_the_rest_measures_as_from_rest() {
    for (const Model &model : kModels) {
        for (const float seconds : kPreHeatS)
            assertAsFromRest(model, autotuneAfter(model, 85.0f, 0.0f, 6.0f, seconds, true));
    }
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_nothing_starts_without_a_request);
    RUN_TEST(test_a_machine_long_in_standby_starts_at_once_and_once);
    RUN_TEST(test_the_rest_counts_from_the_last_heat);
    RUN_TEST(test_a_running_pump_is_no_rest);
    RUN_TEST(test_heat_during_the_wait_starts_the_rest_again);
    RUN_TEST(test_it_gives_up_when_the_rest_does_not_come);
    RUN_TEST(test_a_dropped_autotune_does_not_start);
    RUN_TEST(test_a_lost_link_starts_the_rest_again);
    RUN_TEST(test_the_millisecond_counter_may_wrap);
    RUN_TEST(test_an_autotune_right_after_heating_measures_a_window_that_trips);
    RUN_TEST(test_an_autotune_after_heating_and_the_rest_measures_as_from_rest);
    RUN_TEST(test_an_autotune_right_after_a_flush_measures_a_short_dead_time);
    RUN_TEST(test_the_short_dead_time_is_1_to_6_s_on_this_boiler);
    RUN_TEST(test_an_autotune_after_a_flush_and_the_rest_measures_as_from_rest);
    return UNITY_END();
}
