// Unit test: the real Heater, its autotune loop and its reported duty, with a host clock and GPIO.
// pio test -e native -f fork/test_heater_autotune

// Turns on the contents of native_stubs/Arduino.h, which is empty for the other suites that share the include path.
#define GM_TEST_HEATER_AUTOTUNE_STUBS

#include <unity.h>

#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

#include <Arduino.h>
#include <gm_task_watchdog.h>

static uint32_t fakeMillis = 0;
static std::vector<uint32_t> heartbeatTimes;
static std::vector<uint32_t> heaterOnTimes;

unsigned long millis() { return fakeMillis; }
unsigned long micros() { return fakeMillis * 1000UL; }
void pinMode(uint8_t, int) {}
void digitalWrite(uint8_t, int value) {
    if (value == HIGH)
        heaterOnTimes.push_back(fakeMillis);
}
void fakeAdvanceMillis(uint32_t milliseconds) { fakeMillis += milliseconds; }
void recordTaskAlive(task_watchdog::Task) { heartbeatTimes.push_back(fakeMillis); }

#define GM_PLATFORM_STM32
#define MAX31855THERMOCOUPLE_H
#include "Autotune/Autotune.cpp"
#include "SimplePID/SimplePID.cpp"
#include "peripherals/Heater.cpp"
#include "peripherals/TemperatureSensor.h"

float TemperatureSensor::read() { return 0.0f; }
bool TemperatureSensor::isErrorState() { return false; }
void TemperatureSensor::setup() {}

HeaterCoordinator::HeaterCoordinator(Heater *, Heater *) {}
void HeaterCoordinator::configure(bool, uint32_t) {}
void HeaterCoordinator::request(Heater *heater, bool on) { heater->writeOutput(on); }

namespace {

class FlatSensor : public TemperatureSensor {
  public:
    float read() override { return 20.0f; }
    bool isErrorState() override { return failed; }
    void setup() override {}
    bool failed = false;
};

void resetFakes() {
    fakeMillis = 0;
    heartbeatTimes.clear();
    heaterOnTimes.clear();
}

void test_autotune_reaches_full_power_without_starving_watchdog() {
    resetFakes();
    FlatSensor sensor;
    int errorCount = 0;
    int resultCount = 0;
    int timeoutCount = 0;
    Heater heater(
        &sensor, 15, [&errorCount]() { errorCount++; },
        [&resultCount](float, float, float, float, float, float, float) { resultCount++; },
        [&timeoutCount]() { timeoutCount++; });

    heater.autotune(30, 6, 1360);
    heater.loop();

    TEST_ASSERT_FALSE_MESSAGE(heaterOnTimes.empty(), "heater never reached full power after the baseline");
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(5000, heaterOnTimes.front());
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(10000, heaterOnTimes.front());
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(30, heartbeatTimes.size());
    for (size_t i = 1; i < heartbeatTimes.size(); ++i) {
        TEST_ASSERT_LESS_OR_EQUAL_UINT32_MESSAGE(1000, heartbeatTimes[i] - heartbeatTimes[i - 1],
                                                 "heater task heartbeat gap exceeds the STM32 watchdog budget");
    }
    TEST_ASSERT_EQUAL(1, timeoutCount);
    TEST_ASSERT_EQUAL(0, errorCount);
    TEST_ASSERT_EQUAL(0, resultCount);
    TEST_ASSERT_FALSE(heater.isAutotuning());
}

// A boiler with dead time and a first-order lag, as the autotune models it: from 20 C, once the heater has been on for
// kDelayS, the reading rises towards kRate C/s with the time constant kLagS. Heater::loopAutotune() reads it once a second.
class StepSensor : public TemperatureSensor {
  public:
    static constexpr float kDelayS = 9.0f;
    static constexpr float kLagS = 4.6f;
    static constexpr float kRate = 1.48f;
    float read() override {
        if (heaterOnTimes.empty())
            return 20.0f;
        const float t = (static_cast<float>(fakeMillis - heaterOnTimes.front())) / 1000.0f - kDelayS;
        if (t <= 0.0f)
            return 20.0f;
        return 20.0f + kRate * (t - kLagS * (1.0f - std::exp(-t / kLagS)));
    }
    bool isErrorState() override { return false; }
    void setup() override {}
};

void test_autotune_reports_the_step_response_it_measured() {
    resetFakes();
    StepSensor sensor;
    int resultCount = 0;
    float delayS = 0.0f;
    float lagS = 0.0f;
    float rate = 0.0f;
    Heater heater(
        &sensor, 15, []() {},
        [&](float, float, float, float, float d, float l, float r) {
            resultCount++;
            delayS = d;
            lagS = l;
            rate = r;
        });
    heater.autotune(120, 6, 1360);
    heater.loop();
    TEST_ASSERT_EQUAL(1, resultCount);
    // The identification is coarse (one sample a second, a 6-sample slope, 5 confirmations). Here it gives 13.0 s, 3.5 s and
    // 1.35 C/s: the dead time long and the rate low, both of which make the heater-rise check's window longer, not shorter.
    TEST_ASSERT_TRUE(delayS >= StepSensor::kDelayS && delayS <= StepSensor::kDelayS + 5.0f);
    TEST_ASSERT_TRUE(lagS > 0.0f && lagS <= StepSensor::kLagS);
    TEST_ASSERT_TRUE(rate > 0.85f * StepSensor::kRate && rate <= StepSensor::kRate);
}

// Runs the heater at a setpoint far above the sensor's 20 C until the PID reports an output.
void heatUntilReported(Heater &heater) {
    heater.setTunings(58.0f, 1.0f, 249.0f);
    heater.setSetpoint(93.0f);
    for (int i = 0; i < 5; ++i) {
        fakeAdvanceMillis(1000);
        heater.loop();
    }
    TEST_ASSERT_GREATER_THAN_FLOAT(0.0f, heater.getDutyCycle());
}

void test_duty_is_zero_once_the_heater_is_off() {
    resetFakes();
    FlatSensor sensor;
    Heater heater(&sensor, 15, []() {}, [](float, float, float, float, float, float, float) {});

    heatUntilReported(heater);
    heater.stop();
    TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.0f, heater.getDutyCycle(), "after stop(), before the heater task's next pass");
    heater.loop();
    TEST_ASSERT_EQUAL_FLOAT(0.0f, heater.getDutyCycle());

    heatUntilReported(heater);
    heater.setSetpoint(0.0f);
    heater.loop();
    TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.0f, heater.getDutyCycle(), "with no setpoint");

    heatUntilReported(heater);
    sensor.failed = true;
    heater.loop();
    TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.0f, heater.getDutyCycle(), "with a failed sensor");
}

} // namespace

void setUp() {}
void tearDown() {}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_autotune_reaches_full_power_without_starving_watchdog);
    RUN_TEST(test_duty_is_zero_once_the_heater_is_off);
    RUN_TEST(test_autotune_reports_the_step_response_it_measured);
    return UNITY_END();
}
