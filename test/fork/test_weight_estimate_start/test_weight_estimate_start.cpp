// Pins when the weight estimate without a scale starts counting (GM_WEIGHT_COUNT_FROM_PRESSURE, PressureController's
// virtualScale()): from the first time the pressure passes 0.8 bar, and what two weighed shots then come to.
#include <unity.h>

#include <cmath>
#include <cstddef>

// The fork's start is compiled in by this flag, as in the BlackPill build.
#define GM_WEIGHT_COUNT_FROM_PRESSURE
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
    float pumpPercent;
};

// Two shots on the owner's machine, 2026-12-31: "9 Bar Espresso" with a 36 g target, pump coefficients 5.454,2.906.
// The pressure is the shot history's, every 0.5 s up to the stop; the pump power is what the controller's pressure
// control gives for it. The firmware estimated 36.2 g and 36.1 g; the cups weighed 46 g and 46.4 g on a kitchen
// scale (L-T603-2).
constexpr Sample SHOT_59[] = {
    {0.00f, 0.30f, 0.00f},    {0.50f, 0.36f, 100.00f},  {1.00f, 0.60f, 100.00f},  {1.50f, 0.60f, 100.00f},
    {2.00f, 0.60f, 100.00f},  {2.50f, 0.60f, 100.00f},  {3.00f, 0.60f, 100.00f},  {3.50f, 0.60f, 100.00f},
    {4.00f, 0.60f, 100.00f},  {4.50f, 0.60f, 100.00f},  {5.00f, 0.60f, 100.00f},  {5.50f, 0.60f, 100.00f},
    {6.00f, 0.60f, 100.00f},  {6.50f, 0.63f, 100.00f},  {7.00f, 0.96f, 100.00f},  {7.50f, 1.30f, 100.00f},
    {8.00f, 1.86f, 100.00f},  {8.50f, 2.99f, 100.00f},  {9.00f, 5.29f, 100.00f},  {9.50f, 8.03f, 100.00f},
    {10.00f, 8.73f, 42.66f},  {10.50f, 8.93f, 38.57f},  {11.00f, 8.97f, 35.22f},  {11.50f, 8.97f, 37.28f},
    {12.00f, 8.87f, 42.47f},  {12.50f, 8.93f, 47.21f},  {13.00f, 8.90f, 47.74f},  {13.50f, 8.80f, 54.91f},
    {14.00f, 8.87f, 58.77f},  {14.50f, 8.80f, 66.23f},  {15.00f, 8.80f, 72.41f},  {15.50f, 8.80f, 78.46f},
    {16.00f, 8.87f, 81.72f},  {16.50f, 8.80f, 88.93f},  {17.00f, 8.90f, 92.11f},  {17.50f, 8.87f, 94.83f},
    {18.00f, 8.77f, 100.00f}, {18.50f, 8.57f, 100.00f}, {19.00f, 8.47f, 100.00f}, {19.50f, 8.37f, 100.00f},
    {20.00f, 8.20f, 100.00f}, {20.50f, 8.10f, 100.00f}, {21.00f, 8.07f, 100.00f}, {21.50f, 8.00f, 100.00f},
    {22.00f, 7.97f, 100.00f}, {22.50f, 7.90f, 100.00f}, {23.00f, 7.90f, 100.00f}, {23.50f, 7.80f, 100.00f},
    {24.00f, 7.80f, 100.00f}, {24.50f, 7.80f, 100.00f}, {24.67f, 7.80f, 100.00f}};
constexpr float SHOT_59_WEIGHED_G = 46.0f;

constexpr Sample SHOT_60[] = {
    {0.00f, 0.40f, 0.00f},    {0.50f, 0.41f, 100.00f},  {1.00f, 0.50f, 100.00f},  {1.50f, 0.50f, 100.00f},
    {2.00f, 0.50f, 100.00f},  {2.50f, 0.50f, 100.00f},  {3.00f, 0.40f, 100.00f},  {3.50f, 0.41f, 100.00f},
    {4.00f, 0.50f, 100.00f},  {4.50f, 0.51f, 100.00f},  {5.00f, 0.51f, 100.00f},  {5.50f, 0.51f, 100.00f},
    {6.00f, 0.51f, 100.00f},  {6.50f, 0.60f, 100.00f},  {7.00f, 0.60f, 100.00f},  {7.50f, 0.60f, 100.00f},
    {8.00f, 0.61f, 100.00f},  {8.50f, 0.61f, 100.00f},  {9.00f, 0.70f, 100.00f},  {9.50f, 0.81f, 100.00f},
    {10.00f, 1.22f, 100.00f}, {10.50f, 1.74f, 100.00f}, {11.00f, 2.66f, 100.00f}, {11.50f, 4.41f, 100.00f},
    {12.00f, 7.11f, 100.00f}, {12.50f, 8.52f, 50.67f},  {13.00f, 8.91f, 41.73f},  {13.50f, 9.09f, 33.10f},
    {14.00f, 9.00f, 33.76f},  {14.50f, 8.99f, 34.00f},  {15.00f, 8.90f, 39.46f},  {15.50f, 8.89f, 42.85f},
    {16.00f, 8.80f, 51.17f},  {16.50f, 8.80f, 57.47f},  {17.00f, 8.90f, 60.91f},  {17.50f, 8.81f, 65.40f},
    {18.00f, 8.90f, 67.59f},  {18.50f, 8.90f, 70.48f},  {19.00f, 8.90f, 73.55f},  {19.50f, 8.90f, 76.62f},
    {20.00f, 8.90f, 79.70f},  {20.50f, 8.90f, 82.77f},  {21.00f, 8.90f, 85.84f},  {21.50f, 8.99f, 86.58f},
    {22.00f, 8.90f, 90.28f},  {22.50f, 9.00f, 91.18f},  {23.00f, 8.99f, 90.28f},  {23.50f, 8.90f, 94.86f},
    {24.00f, 8.90f, 98.12f},  {24.50f, 8.81f, 100.00f}, {25.00f, 8.80f, 100.00f}, {25.50f, 8.80f, 100.00f},
    {26.00f, 8.80f, 100.00f}, {26.50f, 8.80f, 100.00f}, {27.00f, 8.80f, 100.00f}, {27.50f, 8.80f, 100.00f},
    {28.00f, 8.71f, 100.00f}, {28.47f, 8.70f, 100.00f}};
constexpr float SHOT_60_WEIGHED_G = 46.4f;

// A flush: the water meets no resistance.
constexpr Sample FLUSH[] = {{0.0f, 0.0f, 100.0f}, {1.0f, 0.5f, 100.0f}, {30.0f, 0.5f, 100.0f}};

template <size_t N> Sample sampleAt(const Sample (&trace)[N], float seconds) {
    if (seconds <= trace[0].seconds)
        return trace[0];
    for (size_t i = 1; i < N; i++) {
        if (seconds <= trace[i].seconds) {
            const float part = (seconds - trace[i - 1].seconds) / (trace[i].seconds - trace[i - 1].seconds);
            return {seconds, trace[i - 1].bar + part * (trace[i].bar - trace[i - 1].bar),
                    trace[i - 1].pumpPercent + part * (trace[i].pumpPercent - trace[i - 1].pumpPercent)};
        }
    }
    return trace[N - 1];
}

// A brew as DimmedPump runs it: 60 updates a second, the valve open, tared at the start. The pump power comes from
// the trace, so the estimate does not depend on the pressure control's tuning.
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
        controller.setPumpFlowCoeff(5.454f, 2.906f); // the owner's calibration at the time of both shots
        controller.tare();
        controller.reset();
    }

    // Replays the trace up to `seconds` and returns the estimate in grams.
    template <size_t N> float runUntil(const Sample (&trace)[N], float seconds) {
        for (; static_cast<float>(updates) * DT <= seconds; updates++) {
            const Sample now = sampleAt(trace, static_cast<float>(updates) * DT);
            pressure = now.bar;
            pumpPower = now.pumpPercent;
            controller.update(PressureController::ControlMode::POWER);
        }
        return controller.getCoffeeOutputEstimate();
    }
};

void test_weighed_shots_end_close_to_the_cup() {
    Brew first;
    TEST_ASSERT_FLOAT_WITHIN(2.0f, SHOT_59_WEIGHED_G, first.runUntil(SHOT_59, 24.67f));
    Brew second;
    TEST_ASSERT_FLOAT_WITHIN(2.0f, SHOT_60_WEIGHED_G, second.runUntil(SHOT_60, 28.47f));
}

void test_count_starts_when_the_pressure_passes_0_8_bar() {
    // Shot 60 is at 0.7 bar at 9 s and at 1.2 bar at 10 s; upstream's rule alone starts at 14.7 s.
    Brew brew;
    TEST_ASSERT_EQUAL_FLOAT(0.0f, brew.runUntil(SHOT_60, 9.0f));
    TEST_ASSERT_GREATER_THAN_FLOAT(1.0f, brew.runUntil(SHOT_60, 10.5f));
}

void test_start_has_no_jump() {
    Brew brew;
    // The allowance for missed drops belongs to upstream's start; here the count rises from 0 at the pump's flow.
    float last = brew.runUntil(SHOT_60, 9.0f);
    for (float seconds = 9.1f; seconds < 12.0f; seconds += 0.1f) {
        const float now = brew.runUntil(SHOT_60, seconds);
        TEST_ASSERT_FLOAT_WITHIN(0.7f, last, now); // under 7 ml/s, more than the pump gives
        last = now;
    }
}

void test_no_count_below_the_pressure_of_a_puck() {
    Brew brew;
    TEST_ASSERT_EQUAL_FLOAT(0.0f, brew.runUntil(FLUSH, 30.0f));
}

void test_tare_starts_the_next_shot_from_empty() {
    Brew brew;
    brew.runUntil(SHOT_59, 24.67f);
    // Between two shots the controller goes on updating with the valve shut, and its pressure filter comes down.
    brew.valve = 0;
    brew.pressure = 0.0f;
    brew.pumpPower = 0.0f;
    for (int i = 0; i < 600; i++)
        brew.controller.update(PressureController::ControlMode::POWER);
    brew.valve = 1;
    brew.controller.tare();
    brew.controller.reset();
    brew.updates = 0;
    TEST_ASSERT_EQUAL_FLOAT(0.0f, brew.runUntil(SHOT_60, 5.0f));
    TEST_ASSERT_FLOAT_WITHIN(2.0f, SHOT_60_WEIGHED_G, brew.runUntil(SHOT_60, 28.47f));
}

} // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_weighed_shots_end_close_to_the_cup);
    RUN_TEST(test_count_starts_when_the_pressure_passes_0_8_bar);
    RUN_TEST(test_start_has_no_jump);
    RUN_TEST(test_no_count_below_the_pressure_of_a_puck);
    RUN_TEST(test_tare_starts_the_next_shot_from_empty);
    return UNITY_END();
}
