// Unit tests: the pure parts of the STM32 build's stale-pressure guard (ports/stm32/stm32_compat/src/gm_pressure_guard_logic.h):
// when the pressure reading counts as stale, and when the controller raises and clears its pressure sensor error. Also checks
// the times against the bus recovery's (gm_i2c_recovery_logic.h). Host-side: pio test -e native -f test_pressure_guard.

#include <unity.h>

#include <stdint.h>

#include "../../ports/stm32/stm32_compat/src/gm_i2c_recovery_logic.h"
#include "../../ports/stm32/stm32_compat/src/gm_pressure_guard_logic.h"

namespace pg = pressure_guard;
using pg::Action;

void setUp() {}
void tearDown() {}

constexpr int64_t MS = 1000;
constexpr int64_t SAMPLE_US = 2000; // 500 SPS (L-155)

// Samples every 2 ms from `from` up to and including `to`.
void sampleEvery2ms(pg::Freshness &f, int64_t from, int64_t to) {
    for (int64_t t = from; t <= to; t += SAMPLE_US)
        f.sample(t);
}

// ---- Freshness --------------------------------------------------------------------------------------------------------------
void test_nothing_is_stale_before_the_check_is_armed() {
    pg::Freshness f;
    TEST_ASSERT_FALSE(f.stale(0));
    TEST_ASSERT_FALSE(f.stale(3600000 * MS));
    TEST_ASSERT_FALSE(f.staleFor(3600000 * MS, pg::FAULT_MS));
    TEST_ASSERT_FALSE(f.freshFor(3600000 * MS, 0));
    TEST_ASSERT_EQUAL_INT64(0, f.ageUs(3600000 * MS));
}

void test_samples_every_2ms_are_never_stale() {
    pg::Freshness f;
    f.start(0);
    for (int64_t t = 0; t <= 5000 * MS; t += SAMPLE_US) {
        TEST_ASSERT_EQUAL_INT64(0, f.sample(t));
        TEST_ASSERT_FALSE(f.stale(t + SAMPLE_US - 1));
    }
    TEST_ASSERT_TRUE(f.freshFor(5000 * MS, pg::CLEAR_MS));
}

void test_stale_after_more_than_100ms_without_a_sample() {
    pg::Freshness f;
    f.start(0);
    f.sample(10 * MS);
    TEST_ASSERT_FALSE(f.stale(110 * MS)); // exactly STALE_MS: not yet
    TEST_ASSERT_TRUE(f.stale(110 * MS + 1));
    TEST_ASSERT_EQUAL_INT64(100 * MS + 1, f.ageUs(110 * MS + 1));
}

void test_armed_with_no_sample_goes_stale_too() {
    pg::Freshness f;
    f.start(1000 * MS);
    TEST_ASSERT_FALSE(f.stale(1100 * MS));
    TEST_ASSERT_TRUE(f.stale(1100 * MS + 1));
    TEST_ASSERT_TRUE(f.staleFor(2000 * MS + 1, pg::FAULT_MS));
}

void test_the_late_first_sample_after_start_logs_no_gap() {
    pg::Freshness f;
    f.start(0);
    TEST_ASSERT_EQUAL_INT64(0, f.sample(150 * MS)); // the ADC's own start-up, not an outage
    TEST_ASSERT_EQUAL_INT64(0, f.sample(152 * MS));
    TEST_ASSERT_EQUAL_INT64(300 * MS, f.sample(452 * MS)); // a real gap after that is reported
}

void test_a_gap_reports_its_length_and_restarts_the_fresh_run() {
    pg::Freshness f;
    f.start(0);
    sampleEvery2ms(f, 0, 2000 * MS);
    TEST_ASSERT_TRUE(f.freshFor(2000 * MS, pg::CLEAR_MS));
    TEST_ASSERT_EQUAL_INT64(400 * MS, f.sample(2400 * MS));
    TEST_ASSERT_FALSE(f.freshFor(2400 * MS, pg::CLEAR_MS));
    sampleEvery2ms(f, 2402 * MS, 3398 * MS);
    TEST_ASSERT_FALSE(f.freshFor(3398 * MS, pg::CLEAR_MS));
    f.sample(3400 * MS);
    TEST_ASSERT_TRUE(f.freshFor(3400 * MS, pg::CLEAR_MS));
}

void test_a_gap_of_100ms_or_less_is_no_gap() {
    pg::Freshness f;
    f.start(0);
    sampleEvery2ms(f, 0, 1000 * MS);
    TEST_ASSERT_EQUAL_INT64(0, f.sample(1100 * MS)); // 100 ms
    TEST_ASSERT_TRUE(f.freshFor(1100 * MS, pg::CLEAR_MS));
}

void test_fresh_needs_the_reading_to_be_fresh_now() {
    pg::Freshness f;
    f.start(0);
    sampleEvery2ms(f, 0, 2000 * MS);
    TEST_ASSERT_TRUE(f.freshFor(2100 * MS, pg::CLEAR_MS));
    TEST_ASSERT_FALSE(f.freshFor(2100 * MS + 1, pg::CLEAR_MS)); // stale now, whatever came before
}

// ---- decide() ---------------------------------------------------------------------------------------------------------------
void test_no_error_while_samples_come() {
    pg::Freshness f;
    f.start(0);
    for (int64_t t = 0; t <= 10000 * MS; t += 250 * MS) {
        sampleEvery2ms(f, t, t + 248 * MS);
        TEST_ASSERT_TRUE(pg::decide(t + 249 * MS, f, true, false) == Action::NONE);
    }
}

void test_raised_once_stale_for_a_second_while_regulating() {
    pg::Freshness f;
    f.start(0);
    sampleEvery2ms(f, 0, 500 * MS);
    TEST_ASSERT_TRUE(pg::decide(1500 * MS, f, true, false) == Action::NONE); // exactly FAULT_MS
    TEST_ASSERT_TRUE(pg::decide(1500 * MS + 1, f, true, false) == Action::RAISE);
}

void test_a_stale_reading_without_a_target_raises_nothing() {
    pg::Freshness f;
    f.start(0);
    f.sample(0);
    TEST_ASSERT_TRUE(pg::decide(3600000 * MS, f, false, false) == Action::NONE); // in Standby, a power command, a flush
    // As soon as the pump gets a pressure or flow target the error comes, at the next pass.
    TEST_ASSERT_TRUE(pg::decide(3600000 * MS + 250 * MS, f, true, false) == Action::RAISE);
}

void test_a_short_outage_while_regulating_raises_nothing() {
    // A stuck bus that the first recovery frees: up to about 0.6 s without samples.
    pg::Freshness f;
    f.start(0);
    sampleEvery2ms(f, 0, 1000 * MS);
    for (int64_t t = 1000 * MS; t < 1600 * MS; t += 250 * MS)
        TEST_ASSERT_TRUE(pg::decide(t, f, true, false) == Action::NONE);
    sampleEvery2ms(f, 1600 * MS, 3000 * MS);
    TEST_ASSERT_TRUE(pg::decide(3000 * MS, f, true, false) == Action::NONE);
}

void test_cleared_once_samples_came_for_a_second() {
    pg::Freshness f;
    f.start(0);
    f.sample(0);
    TEST_ASSERT_TRUE(pg::decide(5000 * MS, f, true, false) == Action::RAISE);
    // Still nothing: stays raised, whether or not the pump has a target (the stop has turned it off).
    TEST_ASSERT_TRUE(pg::decide(6000 * MS, f, false, true) == Action::NONE);
    sampleEvery2ms(f, 6000 * MS, 6998 * MS);
    TEST_ASSERT_TRUE(pg::decide(6998 * MS, f, false, true) == Action::NONE);
    f.sample(7000 * MS);
    TEST_ASSERT_TRUE(pg::decide(7000 * MS, f, false, true) == Action::CLEAR);
}

void test_a_flapping_reading_does_not_clear() {
    pg::Freshness f;
    f.start(0);
    f.sample(0);
    TEST_ASSERT_TRUE(pg::decide(2000 * MS, f, true, false) == Action::RAISE);
    int64_t t = 2000 * MS;
    for (int i = 0; i < 20; ++i) { // 0.8 s of samples, then 0.2 s without, again and again
        sampleEvery2ms(f, t, t + 800 * MS);
        TEST_ASSERT_TRUE(pg::decide(t + 800 * MS, f, false, true) == Action::NONE);
        t += 1000 * MS;
        TEST_ASSERT_TRUE(pg::decide(t, f, false, true) == Action::NONE);
    }
}

void test_raised_is_the_callers_state() {
    // The controller keeps the state (its errorState). If something else holds the error, it asks with raised = false and
    // gets RAISE again on every pass, which it then ignores; nothing is lost when that other error clears.
    pg::Freshness f;
    f.start(0);
    f.sample(0);
    TEST_ASSERT_TRUE(pg::decide(2000 * MS, f, true, false) == Action::RAISE);
    TEST_ASSERT_TRUE(pg::decide(2250 * MS, f, true, false) == Action::RAISE);
}

// ---- The times fit together ------------------------------------------------------------------------------------------------
void test_the_times_fit_together() {
    // A failed transfer on a stuck bus waits out the core's 100 ms (twi.c I2C_TIMEOUT_TICK) plus up to 25 ms for the HAL's
    // busy flag, and the first failed step may make two: the first recovery and a sample after it come well inside FAULT_MS,
    // so a glitch it frees costs a pause, not the shot.
    constexpr uint32_t STUCK_TRANSFER_MS = 125;
    constexpr uint32_t TRANSFERS = i2c_recovery::FAILURES_BEFORE_RECOVERY + 1;
    TEST_ASSERT_TRUE(TRANSFERS * STUCK_TRANSFER_MS + pg::STALE_MS < pg::FAULT_MS);
    // Six 60 Hz control passes at least, 50 samples at 500 SPS.
    TEST_ASSERT_TRUE(pg::STALE_MS * 60 >= 6 * 1000);
    TEST_ASSERT_TRUE(pg::STALE_MS * MS >= 50 * SAMPLE_US);
    TEST_ASSERT_TRUE(pg::STALE_MS < pg::FAULT_MS);
    // A bus that fails and recovers by turns, at the recovery's shortest interval, never clears the error.
    TEST_ASSERT_TRUE(pg::CLEAR_MS >= 2 * i2c_recovery::FIRST_RETRY_MS);
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_nothing_is_stale_before_the_check_is_armed);
    RUN_TEST(test_samples_every_2ms_are_never_stale);
    RUN_TEST(test_stale_after_more_than_100ms_without_a_sample);
    RUN_TEST(test_armed_with_no_sample_goes_stale_too);
    RUN_TEST(test_the_late_first_sample_after_start_logs_no_gap);
    RUN_TEST(test_a_gap_reports_its_length_and_restarts_the_fresh_run);
    RUN_TEST(test_a_gap_of_100ms_or_less_is_no_gap);
    RUN_TEST(test_fresh_needs_the_reading_to_be_fresh_now);
    RUN_TEST(test_no_error_while_samples_come);
    RUN_TEST(test_raised_once_stale_for_a_second_while_regulating);
    RUN_TEST(test_a_stale_reading_without_a_target_raises_nothing);
    RUN_TEST(test_a_short_outage_while_regulating_raises_nothing);
    RUN_TEST(test_cleared_once_samples_came_for_a_second);
    RUN_TEST(test_a_flapping_reading_does_not_clear);
    RUN_TEST(test_raised_is_the_callers_state);
    RUN_TEST(test_the_times_fit_together);
    return UNITY_END();
}
