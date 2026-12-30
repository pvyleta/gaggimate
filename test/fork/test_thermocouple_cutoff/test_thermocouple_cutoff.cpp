// Unit tests: the boiler's over-temperature and read-error cut-off, in the real Max31855Thermocouple::loop()
// (lib/GaggiMateController/src/peripherals/Max31855Thermocouple.cpp, compiled with GM_PLATFORM_STM32 as the STM32 build does,
// so its filter seeding and watchdog mark are in) with a scripted MAX31855 chip (native_stubs/MAX31855.h). The cut-off calls
// the error callback, which on the controller is GaggiMateController::thermalRunawayShutdown(): heater, pump and valve off,
// and the error to the module (T-83).
// fork/sim-stm32/tests/runaway.robot runs the same stop on the real binary in Renode; this suite pins its limits.
// pio test -e native -f fork/test_thermocouple_cutoff

// Turns on test_heater_autotune's native_stubs/Arduino.h (Arduino and log stubs), which is on every native suite's path.
#define GM_TEST_HEATER_AUTOTUNE_STUBS

#include <unity.h>

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include <Arduino.h>
#include <gm_task_watchdog.h>

static uint32_t fakeMillis = 0;
unsigned long millis() { return fakeMillis; }
unsigned long micros() { return fakeMillis * 1000UL; }
void pinMode(uint8_t, int) {}
void digitalWrite(uint8_t, int) {}
void fakeAdvanceMillis(uint32_t milliseconds) { fakeMillis += milliseconds; }
void recordTaskAlive(task_watchdog::Task) {}

#define GM_PLATFORM_STM32
#include "peripherals/Max31855Thermocouple.cpp"

// Declared in TemperatureSensor.h; Max31855Thermocouple overrides all three, but its base still needs a vtable.
float TemperatureSensor::read() { return 0.0f; }
bool TemperatureSensor::isErrorState() { return false; }
void TemperatureSensor::setup() {}

namespace {

constexpr float BOILER = 93.0f;

int trips = 0;
std::vector<float> reported;

Max31855Thermocouple makeSensor() {
    trips = 0;
    reported.clear();
    MAX31855::reads = 0;
    return Max31855Thermocouple(0, 0, 0, [](float temperature) { reported.push_back(temperature); }, []() { ++trips; });
}

// One pass of the monitor task (every 250 ms on the controller) with the chip answering `status` and `temperature`.
void pass(Max31855Thermocouple &sensor, uint8_t status, float temperature) {
    MAX31855::nextStatus = status;
    MAX31855::nextTemperature = temperature;
    sensor.loop();
}

void goodReads(Max31855Thermocouple &sensor, int count, float temperature = BOILER) {
    for (int i = 0; i < count; ++i)
        pass(sensor, STATUS_OK, temperature);
}

void failedReads(Max31855Thermocouple &sensor, int count) {
    for (int i = 0; i < count; ++i)
        pass(sensor, STATUS_OPEN_CIRCUIT, 0.0f);
}

} // namespace

void setUp() {}
void tearDown() {}

void test_the_limits_are_ten_errors_in_twenty_reads_and_170_C() {
    TEST_ASSERT_EQUAL_INT(20, MAX31855_ERROR_WINDOW);
    TEST_ASSERT_EQUAL_INT(10, MAX31855_MAX_ERRORS);
    TEST_ASSERT_EQUAL_FLOAT(170.0f, static_cast<float>(MAX_SAFE_TEMP));
}

void test_a_fresh_sensor_reads_as_an_error_until_its_first_valid_read() {
    // Hard rule 1's hold: Heater::loop() keeps the heater off while isErrorState() is true, and a fresh sensor is in that
    // state because its temperature starts at 0 (isErrorState() treats 0 C or below as an error), not because of the count.
    Max31855Thermocouple sensor = makeSensor();
    TEST_ASSERT_TRUE(sensor.isErrorState());
    TEST_ASSERT_EQUAL_FLOAT(0.0f, sensor.read());

    // Failed reads leave the temperature at 0; three are well under the ten that trip the cut-off.
    failedReads(sensor, 3);
    TEST_ASSERT_EQUAL_INT(0, trips);
    TEST_ASSERT_TRUE(sensor.isErrorState());
    TEST_ASSERT_EQUAL_FLOAT(0.0f, sensor.read());
    TEST_ASSERT_EQUAL_INT(0, static_cast<int>(reported.size()));

    // The first valid sample seeds the filter (ThermocoupleFilter.h), so the reading is the sample itself, and three errors
    // in the window are below the limit.
    goodReads(sensor, 1);
    TEST_ASSERT_EQUAL_INT(0, trips);
    TEST_ASSERT_FALSE(sensor.isErrorState());
    TEST_ASSERT_EQUAL_FLOAT(BOILER, sensor.read());
}

void test_nine_failed_reads_in_twenty_do_not_trip() {
    Max31855Thermocouple sensor = makeSensor();
    goodReads(sensor, 1);
    failedReads(sensor, 9);
    goodReads(sensor, 10);
    TEST_ASSERT_EQUAL_INT(0, trips);
    TEST_ASSERT_FALSE(sensor.isErrorState());
    TEST_ASSERT_EQUAL_FLOAT(BOILER, sensor.read());
}

void test_the_tenth_failed_read_trips_on_the_next_pass() {
    Max31855Thermocouple sensor = makeSensor();
    goodReads(sensor, 1);
    failedReads(sensor, 10);
    // The check runs at the start of a pass, before the read: the 10th error is counted, not yet acted on.
    TEST_ASSERT_EQUAL_INT(0, trips);
    // The heater already sees no temperature (Heater::loop() switches off on an error state).
    TEST_ASSERT_TRUE(sensor.isErrorState());
    TEST_ASSERT_EQUAL_FLOAT(0.0f, sensor.read());

    const int readsBefore = MAX31855::reads;
    goodReads(sensor, 1);
    TEST_ASSERT_EQUAL_INT(1, trips);
    TEST_ASSERT_EQUAL_INT(readsBefore, MAX31855::reads); // the tripping pass does not read the chip
}

void test_a_valid_read_of_zero_or_below_counts_as_failed() {
    Max31855Thermocouple sensor = makeSensor();
    goodReads(sensor, 1);
    for (int i = 0; i < 5; ++i)
        pass(sensor, STATUS_OK, 0.0f);
    for (int i = 0; i < 5; ++i)
        pass(sensor, STATUS_OK, -3.5f);
    TEST_ASSERT_EQUAL_INT(0, trips);
    goodReads(sensor, 1);
    TEST_ASSERT_EQUAL_INT(1, trips);
    // None of them reached the filter or the callback.
    TEST_ASSERT_EQUAL_INT(1, static_cast<int>(reported.size()));
    TEST_ASSERT_EQUAL_FLOAT(BOILER, reported[0]);
}

void test_a_failed_read_leaves_the_window_after_twenty_reads() {
    Max31855Thermocouple sensor = makeSensor();
    failedReads(sensor, 1);
    goodReads(sensor, 19);
    // The 21st read pushes the first failure out, so these nine make nine in the window, not ten.
    failedReads(sensor, 9);
    goodReads(sensor, 1);
    TEST_ASSERT_EQUAL_INT(0, trips);

    failedReads(sensor, 1); // the tenth in the window
    goodReads(sensor, 1);
    TEST_ASSERT_EQUAL_INT(1, trips);
}

void test_a_steady_170_C_does_not_trip() {
    Max31855Thermocouple sensor = makeSensor();
    goodReads(sensor, 40, 170.0f);
    TEST_ASSERT_EQUAL_INT(0, trips);
    TEST_ASSERT_EQUAL_FLOAT(170.0f, sensor.read());
}

void test_a_filtered_temperature_above_170_C_trips_on_the_next_pass() {
    Max31855Thermocouple sensor = makeSensor();
    goodReads(sensor, 1, 170.5f); // the first valid sample seeds the filter (ThermocoupleFilter.h)
    TEST_ASSERT_EQUAL_INT(0, trips);
    TEST_ASSERT_EQUAL_INT(1, static_cast<int>(reported.size()));

    const int readsBefore = MAX31855::reads;
    goodReads(sensor, 1, BOILER);
    TEST_ASSERT_EQUAL_INT(1, trips);
    TEST_ASSERT_EQUAL_INT(readsBefore, MAX31855::reads);
}

void test_the_limit_applies_to_the_filtered_value_not_one_sample() {
    Max31855Thermocouple sensor = makeSensor();
    goodReads(sensor, 1, 160.0f);
    goodReads(sensor, 1, 200.0f); // 0.2 * 200 + 0.8 * 160 = 168
    goodReads(sensor, 1, 160.0f);
    TEST_ASSERT_EQUAL_INT(0, trips);

    Max31855Thermocouple twice = makeSensor();
    goodReads(twice, 1, 160.0f);
    goodReads(twice, 2, 200.0f); // 168, then 0.2 * 200 + 0.8 * 168 = 174.4
    TEST_ASSERT_EQUAL_INT(0, trips);
    goodReads(twice, 1, 160.0f);
    TEST_ASSERT_EQUAL_INT(1, trips);
}

void test_a_trip_holds_until_the_controller_restarts() {
    Max31855Thermocouple sensor = makeSensor();
    goodReads(sensor, 1);
    failedReads(sensor, 10);
    const int readsBefore = MAX31855::reads;
    goodReads(sensor, 30);
    // Every pass calls the callback again (thermalRunawayShutdown() returns at once once its error is latched) and reads
    // nothing, so good reads cannot clear the count.
    TEST_ASSERT_EQUAL_INT(30, trips);
    TEST_ASSERT_EQUAL_INT(readsBefore, MAX31855::reads);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, sensor.read());
}

void test_after_an_over_temperature_trip_read_keeps_the_high_value() {
    // Unlike a read-error trip, read() does not drop to 0: the error state checks only the error count and a reading of
    // 0 C or below. What switches the heater off is the callback, thermalRunawayShutdown(), and the latch it sets.
    Max31855Thermocouple sensor = makeSensor();
    goodReads(sensor, 1, 175.0f);
    goodReads(sensor, 5, BOILER);
    TEST_ASSERT_EQUAL_INT(5, trips);
    TEST_ASSERT_FALSE(sensor.isErrorState());
    TEST_ASSERT_EQUAL_FLOAT(175.0f, sensor.read());
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_the_limits_are_ten_errors_in_twenty_reads_and_170_C);
    RUN_TEST(test_a_fresh_sensor_reads_as_an_error_until_its_first_valid_read);
    RUN_TEST(test_nine_failed_reads_in_twenty_do_not_trip);
    RUN_TEST(test_the_tenth_failed_read_trips_on_the_next_pass);
    RUN_TEST(test_a_valid_read_of_zero_or_below_counts_as_failed);
    RUN_TEST(test_a_failed_read_leaves_the_window_after_twenty_reads);
    RUN_TEST(test_a_steady_170_C_does_not_trip);
    RUN_TEST(test_a_filtered_temperature_above_170_C_trips_on_the_next_pass);
    RUN_TEST(test_the_limit_applies_to_the_filtered_value_not_one_sample);
    RUN_TEST(test_a_trip_holds_until_the_controller_restarts);
    RUN_TEST(test_after_an_over_temperature_trip_read_keeps_the_high_value);
    return UNITY_END();
}
