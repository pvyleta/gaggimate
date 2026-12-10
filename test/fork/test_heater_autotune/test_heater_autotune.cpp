// Unit test: the real Heater autotune loop with a host clock and GPIO.
// pio test -e native -f fork/test_heater_autotune

// Turns on the contents of native_stubs/Arduino.h, which is empty for the other suites that share the include path.
#define GM_TEST_HEATER_AUTOTUNE_STUBS

#include <unity.h>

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
    bool isErrorState() override { return false; }
    void setup() override {}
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
        &sensor, 15, [&errorCount]() { errorCount++; }, [&resultCount](float, float, float, float) { resultCount++; },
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

} // namespace

void setUp() {}
void tearDown() {}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_autotune_reaches_full_power_without_starving_watchdog);
    return UNITY_END();
}
