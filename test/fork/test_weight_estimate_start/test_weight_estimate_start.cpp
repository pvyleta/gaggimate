// Pins when the weight estimate without a scale starts counting (GM_WEIGHT_SATURATION_START, PressureController's
// virtualScale()): on upstream's settling of the puck conductance when the pressure rises quickly, and once the puck
// has taken its fill of water when the pressure creeps up for most of the shot.
#include <unity.h>

#include <cmath>
#include <cstddef>

// The fork's start is compiled in by this flag, as in the BlackPill build.
#define GM_WEIGHT_SATURATION_START
// PressureController.cpp needs Arduino.h only for one ESP_LOGI() in reset(); native_stubs/Arduino.h is empty.
#define ESP_LOGI(tag, fmt, ...) ((void)0)

#include "PressureController/PressureController.cpp"
#include "SimpleKalmanFilter/SimpleKalmanFilter.cpp"

void setUp() {}
void tearDown() {}

namespace {

struct Sample {
    float seconds;
    float bar;
};

// Shot 51 on the owner's machine, 2026-12-29: "9 Bar Espresso" with a 36 g target, pump at full power throughout, the
// pressure peaking at 3.6 bar. The shot history's samples, one a second. The firmware estimated 37.0 g; the cup
// weighed 60 g on a kitchen scale.
constexpr Sample SLOW_RISE[] = {{0.3f, 1.2f},  {1.3f, 0.9f},  {2.3f, 0.3f},  {3.3f, 0.7f},  {4.3f, 1.1f},  {5.3f, 1.6f},
                                {6.3f, 2.0f},  {7.3f, 2.4f},  {8.3f, 2.7f},  {9.3f, 3.0f},  {10.3f, 3.2f}, {11.3f, 3.4f},
                                {12.3f, 3.6f}, {13.3f, 3.4f}, {14.3f, 3.0f}, {15.3f, 2.7f}, {15.8f, 2.6f}};
constexpr float SLOW_RISE_WEIGHED_G = 60.0f;

// A made-up shot whose pressure reaches 9 bar within 3 s of the first resistance and stays there.
constexpr Sample FAST_RISE[] = {{0.0f, 0.0f}, {1.0f, 0.3f}, {4.0f, 9.0f}, {25.0f, 9.0f}};
// What upstream's rule alone gives for FAST_RISE: this suite built without GM_WEIGHT_SATURATION_START.
constexpr float FAST_RISE_UPSTREAM_G = 42.7f;

template <size_t N> float pressureAt(const Sample (&trace)[N], float seconds) {
    if (seconds <= trace[0].seconds)
        return trace[0].bar;
    for (size_t i = 1; i < N; i++) {
        if (seconds <= trace[i].seconds) {
            const float part = (seconds - trace[i - 1].seconds) / (trace[i].seconds - trace[i - 1].seconds);
            return trace[i - 1].bar + part * (trace[i].bar - trace[i - 1].bar);
        }
    }
    return trace[N - 1].bar;
}

// A brew at a 9 bar target, as DimmedPump runs it: 60 updates a second, the valve open, tared at the start.
struct Brew {
    static constexpr float DT = 1.0f / 60.0f;

    float pressureTarget = 9.0f;
    float flowTarget = 0.0f;
    float pressure = 0.0f;
    float pumpPower = 0.0f;
    int valve = 1;
    int updates = 0;
    PressureController controller{DT, &pressureTarget, &flowTarget, &pressure, &pumpPower, &valve};

    Brew() {
        controller.setPumpFlowCoeff(9.68f, 4.86f); // the owner's calibration at the time of shot 51
        controller.tare();
        controller.reset();
    }

    // Replays the trace up to `seconds` and returns the estimate in grams.
    template <size_t N> float runUntil(const Sample (&trace)[N], float seconds) {
        for (; static_cast<float>(updates) * DT <= seconds; updates++) {
            pressure = pressureAt(trace, static_cast<float>(updates) * DT);
            controller.update(PressureController::ControlMode::PRESSURE);
        }
        return controller.getCoffeeOutputEstimate();
    }
};

void test_slow_rise_ends_close_to_the_weighed_cup() {
    Brew brew;
    const float estimate = brew.runUntil(SLOW_RISE, 15.8f);
    TEST_ASSERT_FLOAT_WITHIN(8.0f, SLOW_RISE_WEIGHED_G, estimate);
}

void test_slow_rise_counts_before_the_pressure_peaks() {
    Brew brew;
    // 45 ml has gone into the puck shortly before 8 s; upstream's rule alone starts at 12.6 s, after the peak.
    TEST_ASSERT_EQUAL_FLOAT(0.0f, brew.runUntil(SLOW_RISE, 7.0f));
    TEST_ASSERT_GREATER_THAN_FLOAT(5.0f, brew.runUntil(SLOW_RISE, 9.0f));
}

void test_slow_rise_start_has_no_jump() {
    Brew brew;
    // The allowance for missed drops belongs to upstream's start; here the count rises from 0 at the pump's flow.
    float last = brew.runUntil(SLOW_RISE, 7.0f);
    for (float seconds = 7.1f; seconds < 9.0f; seconds += 0.1f) {
        const float now = brew.runUntil(SLOW_RISE, seconds);
        TEST_ASSERT_FLOAT_WITHIN(1.5f, last, now); // under 10 ml/s
        last = now;
    }
}

void test_fast_rise_keeps_upstreams_estimate() {
    Brew brew;
    TEST_ASSERT_FLOAT_WITHIN(0.1f, FAST_RISE_UPSTREAM_G, brew.runUntil(FAST_RISE, 25.0f));
}

void test_no_count_below_the_pressure_of_a_puck() {
    Brew brew;
    // A flush: the water meets no resistance, so nothing of it counts as going into a puck.
    constexpr Sample FLUSH[] = {{0.0f, 0.0f}, {1.0f, 0.5f}, {30.0f, 0.5f}};
    TEST_ASSERT_EQUAL_FLOAT(0.0f, brew.runUntil(FLUSH, 30.0f));
}

void test_tare_starts_the_next_shot_from_empty() {
    Brew brew;
    brew.runUntil(SLOW_RISE, 15.8f);
    brew.controller.tare();
    brew.controller.reset();
    brew.updates = 0;
    TEST_ASSERT_EQUAL_FLOAT(0.0f, brew.runUntil(SLOW_RISE, 7.0f));
    // The pressure filter starts from the last shot's end, not from 0, which moves the start a little.
    TEST_ASSERT_FLOAT_WITHIN(10.0f, SLOW_RISE_WEIGHED_G, brew.runUntil(SLOW_RISE, 15.8f));
}

} // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_slow_rise_ends_close_to_the_weighed_cup);
    RUN_TEST(test_slow_rise_counts_before_the_pressure_peaks);
    RUN_TEST(test_slow_rise_start_has_no_jump);
    RUN_TEST(test_fast_rise_keeps_upstreams_estimate);
    RUN_TEST(test_no_count_below_the_pressure_of_a_puck);
    RUN_TEST(test_tare_starts_the_next_shot_from_empty);
    return UNITY_END();
}
