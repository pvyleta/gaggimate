// The test bench's simulated machine (fork/testbench) against recordings from the owner's machine: it gets the recorded
// heater and pump, and has to come to the recorded temperature and pressure.
#include "../../../fork/testbench/lib/gm_testbench/src/Plant.h"
#include "../test_steam_refill/steamings.h"
#include "recordings.h"
#include <cstdio>
#include <unity.h>

void setUp() {}
void tearDown() {}

static void run(Plant &plant, float seconds, const Plant::Inputs &in) {
    for (float t = 0; t < seconds; t += 0.01f)
        plant.step(0.01f, in);
}

static void test_recorded_shot() {
    Plant plant;
    plant.setTemperature(93.2f);
    float squares = 0, peak = 0;
    int count = 0;
    for (size_t i = 1; i < sizeof(SHOT_60) / sizeof(SHOT_60[0]); i++) {
        const ShotFrame &from = SHOT_60[i - 1], &to = SHOT_60[i];
        Plant::Inputs in;
        in.heater = to.heaterPercent / 100;
        in.pump = to.pumpPercent / 100;
        in.valve = to.second < 29;
        run(plant, to.second - from.second, in);
        printf("%5.1f s: %.1f C (recorded %.1f), %.2f bar (recorded %.2f), cup %.1f g\n", to.second, plant.shown(), to.shownC,
               plant.bar(), to.bar, plant.cup());
        squares += (plant.shown() - to.shownC) * (plant.shown() - to.shownC);
        count++;
        if (in.valve)
            peak = std::max(peak, plant.bar());
    }
    TEST_ASSERT_LESS_THAN_FLOAT(1.5f, std::sqrt(squares / count));
    TEST_ASSERT_FLOAT_WITHIN(1.5f, 9.0f, peak);
    TEST_ASSERT_FLOAT_WITHIN(6.0f, 46.4f, plant.cup());
}

static void test_recorded_steaming() {
    Plant plant;
    plant.setTemperature(154.5f);
    float bar = 0, shown = 0;
    const size_t frames = sizeof(WIDE_OPEN) / sizeof(WIDE_OPEN[0]);
    for (size_t i = 1; i < frames; i++) {
        const Frame &from = WIDE_OPEN[i - 1], &to = WIDE_OPEN[i];
        Plant::Inputs in;
        in.heater = to.heaterPercent / 100;
        in.pump = to.pumpMlPerS / 5;
        plant.knob = to.second >= 29 && to.second < 87;
        run(plant, to.second - from.second, in);
        if (i % 5 == 0)
            printf("%5.1f s: %.1f C (recorded %.1f), %.2f bar (recorded %.2f), wand %.1f g\n", to.second, plant.shown(), to.tempC,
                   plant.bar(), to.pressureBar, plant.wand());
        if (to.second <= 80) {
            bar = plant.bar() - to.pressureBar;
            shown = plant.shown() - to.tempC;
        }
    }
    TEST_ASSERT_FLOAT_WITHIN(0.7f, 0, bar);
    TEST_ASSERT_FLOAT_WITHIN(2, 0, shown);
    TEST_ASSERT_FLOAT_WITHIN(6, 22, plant.wand());
}

static void test_no_pressure_without_water_or_mains() {
    for (const bool mains : {true, false}) {
        Plant plant;
        plant.mains = mains;
        plant.tankEmpty = mains;
        run(plant, 20, {1, 1, true});
        TEST_ASSERT_EQUAL_FLOAT(0, plant.cup());
        TEST_ASSERT_EQUAL(mains, plant.shown() > 30);
    }
}

static void test_blind_basket_holds_the_pressure() {
    Plant plant;
    plant.setTemperature(93);
    plant.setBasket(Plant::Basket::Blind);
    run(plant, 20, {0, 1, true});
    TEST_ASSERT_GREATER_THAN_FLOAT(11, plant.bar());
    TEST_ASSERT_LESS_THAN_FLOAT(13, plant.bar());
    TEST_ASSERT_EQUAL_FLOAT(0, plant.cup());
    run(plant, 1, {0, 0, false});
    plant.setBasket(Plant::Basket::None);
    run(plant, 5, {0, 1, true});
    TEST_ASSERT_LESS_THAN_FLOAT(1, plant.bar());
}

static void test_welded_heater_passes_the_cut_off() {
    Plant plant;
    plant.setTemperature(93);
    plant.heaterStuck = true;
    run(plant, 120, {0, 0, false});
    TEST_ASSERT_GREATER_THAN_FLOAT(170, plant.probe());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_recorded_shot);
    RUN_TEST(test_recorded_steaming);
    RUN_TEST(test_no_pressure_without_water_or_mains);
    RUN_TEST(test_blind_basket_holds_the_pressure);
    RUN_TEST(test_welded_heater_passes_the_cut_off);
    return UNITY_END();
}
