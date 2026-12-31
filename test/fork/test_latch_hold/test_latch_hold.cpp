// Unit tests: the latch hold (fork/stm32/lib/runtime/src/LatchHold.h; faults-and-watchdog.md 7.3). Which errors it acts on,
// which outputs count as on, the decision, the race it closes replayed step by step, and the compare-and-set that latches the
// zero-cross fault without overwriting a temperature shutdown. GmControllerHooks::holdLatch() and zeroCrossShutdown() only read
// the controller and call these. Host-side, no FreeRTOS or Arduino runtime: pio test -e native -f fork/test_latch_hold.

#include <unity.h>

#include <atomic>
#include <initializer_list>
#include <stddef.h>
#include <vector>

#include <GaggiMateComm.h>
#include <LatchHold.h>

using latch_hold::Commanded;
using latch_hold::isHeld;
using latch_hold::latchesUntilRestart;
using latch_hold::latchUnlessLatched;
using latch_hold::Outputs;
using latch_hold::outputsBackOnWhileLatched;
using latch_hold::outputsOf;
using latch_hold::reportChange;

namespace {

constexpr size_t NONE = ERROR_CODE_NONE;
constexpr size_t RUNAWAY = ERROR_CODE_RUNAWAY;
constexpr size_t TIMEOUT = ERROR_CODE_TIMEOUT;
constexpr size_t ZERO_CROSS = ERROR_CODE_ZERO_CROSS;
constexpr size_t HEATER_RISE = ERROR_CODE_HEATER_RISE;
constexpr size_t PRESSURE = ERROR_CODE_PRESSURE_SENSOR;

// Every output off, as stopOutputs() leaves them.
Commanded allOff() { return Commanded{}; }

// An error state that another task changes once, between the caller's load and its first compare-and-set. Behaves as
// std::atomic's compare_exchange_strong(): on a mismatch it leaves the value it found in `expected`.
struct RacyError {
    size_t value;
    size_t raceTo; // what the other task writes
    bool raced = false;
    int compares = 0;
    size_t load() const { return value; }
    bool compare_exchange_strong(size_t &expected, size_t desired) {
        ++compares;
        if (!raced) {
            raced = true;
            value = raceTo;
        }
        if (value != expected) {
            expected = value;
            return false;
        }
        value = desired;
        return true;
    }
};

} // namespace

void setUp() {}
void tearDown() {}

// ---- Which errors ----

void test_the_code_values_are_the_protocols() {
    // The module reads these numbers; the hold must act on the same ones.
    TEST_ASSERT_EQUAL_UINT32(4, RUNAWAY);
    TEST_ASSERT_EQUAL_UINT32(64, ZERO_CROSS);
    TEST_ASSERT_EQUAL_UINT32(65, HEATER_RISE);
    TEST_ASSERT_EQUAL_UINT32(66, PRESSURE);
    TEST_ASSERT_EQUAL_UINT32(5, TIMEOUT);
}

void test_the_over_temperature_shutdown_is_held() { TEST_ASSERT_TRUE(isHeld(RUNAWAY)); }

void test_the_zero_cross_fault_is_held() { TEST_ASSERT_TRUE(isHeld(ZERO_CROSS)); }

void test_the_pressure_sensor_error_is_held() { TEST_ASSERT_TRUE(isHeld(PRESSURE)); }

void test_the_heater_rise_trip_is_held() { TEST_ASSERT_TRUE(isHeld(HEATER_RISE)); }

void test_no_error_is_not_held() { TEST_ASSERT_FALSE(isHeld(NONE)); }

void test_the_link_timeout_is_not_held() {
    // The link-loss stop stops the outputs itself on every loop pass, and the next ping clears it before its command applies.
    TEST_ASSERT_FALSE(isHeld(TIMEOUT));
}

void test_only_the_temperature_zero_cross_and_heater_rise_faults_latch_until_a_restart() {
    TEST_ASSERT_TRUE(latchesUntilRestart(RUNAWAY));
    TEST_ASSERT_TRUE(latchesUntilRestart(ZERO_CROSS));
    TEST_ASSERT_TRUE(latchesUntilRestart(HEATER_RISE));
    TEST_ASSERT_FALSE(latchesUntilRestart(PRESSURE)); // clears by itself
    TEST_ASSERT_FALSE(latchesUntilRestart(TIMEOUT));
    TEST_ASSERT_FALSE(latchesUntilRestart(NONE));
}

// ---- Which outputs ----

void test_all_off_is_off() {
    const Outputs o = outputsOf(allOff());
    TEST_ASSERT_FALSE(o.heaterOn);
    TEST_ASSERT_FALSE(o.waterOn);
    TEST_ASSERT_FALSE(o.relayOn);
}

void test_each_heater_demand_alone_counts() {
    Commanded c = allOff();
    c.heaterSetpoint = 93.0f;
    TEST_ASSERT_TRUE(outputsOf(c).heaterOn);
    c = allOff();
    c.heaterAutotuning = true;
    TEST_ASSERT_TRUE(outputsOf(c).heaterOn);
    c = allOff();
    c.heater2Setpoint = 135.0f;
    TEST_ASSERT_TRUE(outputsOf(c).heaterOn);
    c = allOff();
    c.heater2Autotuning = true;
    TEST_ASSERT_TRUE(outputsOf(c).heaterOn);
    TEST_ASSERT_FALSE(outputsOf(c).waterOn);
}

void test_each_water_output_alone_counts() {
    Commanded c = allOff();
    c.pumpPower = 0.5f;
    TEST_ASSERT_TRUE(outputsOf(c).waterOn);
    c = allOff();
    c.pumpHasTarget = true;
    TEST_ASSERT_TRUE(outputsOf(c).waterOn);
    c = allOff();
    c.valveOpen = true;
    TEST_ASSERT_TRUE(outputsOf(c).waterOn);
    c = allOff();
    c.refillOpen = true;
    TEST_ASSERT_TRUE(outputsOf(c).waterOn);
    c = allOff();
    c.auxOpen = true;
    TEST_ASSERT_TRUE(outputsOf(c).waterOn);
    TEST_ASSERT_FALSE(outputsOf(c).heaterOn);
}

void test_the_alt_relay_alone_is_stopped_under_each_held_error() {
    Commanded c = allOff();
    c.altOn = true;
    TEST_ASSERT_TRUE(outputsOf(c).relayOn);
    TEST_ASSERT_FALSE(outputsOf(c).heaterOn);
    TEST_ASSERT_FALSE(outputsOf(c).waterOn);
    for (size_t code : {RUNAWAY, ZERO_CROSS, HEATER_RISE, PRESSURE})
        TEST_ASSERT_TRUE(outputsBackOnWhileLatched(isHeld(code), outputsOf(c)));
    for (size_t code : {NONE, TIMEOUT}) // a grind in normal use goes on
        TEST_ASSERT_FALSE(outputsBackOnWhileLatched(isHeld(code), outputsOf(c)));
}

void test_a_setpoint_or_power_of_0_is_off() {
    Commanded c = allOff();
    c.heaterSetpoint = 0.0f;
    c.heater2Setpoint = 0.0f;
    c.pumpPower = 0.0f;
    const Outputs o = outputsOf(c);
    TEST_ASSERT_FALSE(o.heaterOn);
    TEST_ASSERT_FALSE(o.waterOn);
}

// ---- The decision ----

void test_an_output_back_on_while_latched_is_stopped_again() {
    TEST_ASSERT_TRUE(outputsBackOnWhileLatched(true, Outputs{true, false})); // a setpoint or an autotune came back
    TEST_ASSERT_TRUE(outputsBackOnWhileLatched(true, Outputs{false, true})); // the pump or a valve came back
    TEST_ASSERT_TRUE(outputsBackOnWhileLatched(true, Outputs{true, true}));
    TEST_ASSERT_FALSE(outputsBackOnWhileLatched(true, Outputs{false, false})); // all off: nothing to do, no log line
    TEST_ASSERT_FALSE(outputsBackOnWhileLatched(false, Outputs{true, true}));  // no error: normal use
}

void test_a_pump_command_under_the_pressure_sensor_error_is_stopped_and_one_under_a_timeout_is_not() {
    Commanded c = allOff();
    c.pumpPower = 100.0f;
    TEST_ASSERT_TRUE(outputsBackOnWhileLatched(isHeld(PRESSURE), outputsOf(c)));
    TEST_ASSERT_FALSE(outputsBackOnWhileLatched(isHeld(TIMEOUT), outputsOf(c)));
    TEST_ASSERT_FALSE(outputsBackOnWhileLatched(isHeld(NONE), outputsOf(c)));
}

// Under the pressure sensor error the reading is stale, so DimmedPump holds a pressure or flow target at power 0. The target
// is still armed, and the pump would run on it when samples come again: the hold has to see it at power 0.
void test_a_pressure_target_under_the_pressure_sensor_error_is_stopped_though_the_power_reads_0() {
    Commanded c = allOff();
    c.pumpHasTarget = true;
    TEST_ASSERT_EQUAL_FLOAT(0.0f, c.pumpPower);
    TEST_ASSERT_TRUE(outputsBackOnWhileLatched(isHeld(PRESSURE), outputsOf(c)));
    TEST_ASSERT_TRUE(outputsBackOnWhileLatched(isHeld(RUNAWAY), outputsOf(c)));
    TEST_ASSERT_FALSE(outputsBackOnWhileLatched(isHeld(NONE), outputsOf(c)));
}

void test_a_setpoint_that_lands_after_the_trip_is_undone_at_the_next_loop_pass() {
    // The race the hold closes: the boiler handler passes its error check, the trip runs on another task and sets the
    // setpoint to 0, then the handler writes its setpoint back. The hold undoes that at the next loop pass.
    struct Controller {
        size_t error = NONE;
        Commanded outputs = allOff();
        void trip(size_t code) {
            outputs = allOff();
            error = code;
        }
        void loopPass() {
            if (outputsBackOnWhileLatched(isHeld(error), outputsOf(outputs)))
                outputs = allOff(); // stopOutputs()
        }
    };
    for (size_t code : {RUNAWAY, ZERO_CROSS, HEATER_RISE, PRESSURE}) {
        Controller c;
        c.outputs.heaterSetpoint = 93.0f;
        const bool passedCheck = c.error == NONE; // the handler's errorState check
        c.trip(code);                             // a tick: another task stops the outputs
        if (passedCheck)
            c.outputs.heaterSetpoint = 93.0f; // the handler resumes and applies its command
        TEST_ASSERT_EQUAL_FLOAT(93.0f, c.outputs.heaterSetpoint);
        c.loopPass();
        TEST_ASSERT_EQUAL_FLOAT(0.0f, c.outputs.heaterSetpoint);
        TEST_ASSERT_EQUAL_UINT32(code, c.error);
    }
}

// ---- Latching the zero-cross fault ----

void test_the_zero_cross_fault_replaces_none_the_timeout_and_the_pressure_sensor_error() {
    for (size_t from : {NONE, TIMEOUT, PRESSURE}) {
        std::atomic<size_t> error{from};
        TEST_ASSERT_TRUE(latchUnlessLatched(error, ZERO_CROSS));
        TEST_ASSERT_EQUAL_UINT32(ZERO_CROSS, error.load());
    }
}

void test_the_heater_rise_trip_latches_as_the_zero_cross_fault_does() {
    for (size_t from : {NONE, TIMEOUT, PRESSURE}) {
        std::atomic<size_t> error{from};
        TEST_ASSERT_TRUE(latchUnlessLatched(error, HEATER_RISE));
        TEST_ASSERT_EQUAL_UINT32(HEATER_RISE, error.load());
    }
    for (size_t latched : {RUNAWAY, ZERO_CROSS}) {
        std::atomic<size_t> error{latched};
        TEST_ASSERT_FALSE(latchUnlessLatched(error, HEATER_RISE));
        TEST_ASSERT_EQUAL_UINT32(latched, error.load());
    }
    std::atomic<size_t> error{HEATER_RISE};
    TEST_ASSERT_FALSE(latchUnlessLatched(error, ZERO_CROSS)); // and the other way round
    TEST_ASSERT_EQUAL_UINT32(HEATER_RISE, error.load());
}

void test_a_latched_fault_stays_the_one_reported() {
    std::atomic<size_t> error{RUNAWAY};
    TEST_ASSERT_FALSE(latchUnlessLatched(error, ZERO_CROSS));
    TEST_ASSERT_EQUAL_UINT32(RUNAWAY, error.load());
    error = ZERO_CROSS;
    TEST_ASSERT_FALSE(latchUnlessLatched(error, ZERO_CROSS)); // a second fault reports nothing new
    TEST_ASSERT_EQUAL_UINT32(ZERO_CROSS, error.load());
}

void test_a_runaway_latched_between_the_load_and_the_store_is_not_overwritten() {
    // The thermocouple task's shutdown stores RUNAWAY after the loop task read NONE. A check-then-store would overwrite it.
    RacyError error{NONE, RUNAWAY};
    TEST_ASSERT_FALSE(latchUnlessLatched(error, ZERO_CROSS));
    TEST_ASSERT_EQUAL_UINT32(RUNAWAY, error.value);
    TEST_ASSERT_EQUAL_INT(1, error.compares);
}

void test_a_timeout_cleared_between_the_load_and_the_store_is_tried_again() {
    // A ping clears the timeout on the dispatch task after the loop task read it: the fault still latches, from NONE.
    RacyError error{TIMEOUT, NONE};
    TEST_ASSERT_TRUE(latchUnlessLatched(error, ZERO_CROSS));
    TEST_ASSERT_EQUAL_UINT32(ZERO_CROSS, error.value);
    TEST_ASSERT_EQUAL_INT(2, error.compares);
}

// ---- Reporting a change of the pressure sensor error ----

void test_a_change_is_reported_once() {
    for (size_t to : {NONE, PRESSURE}) {
        std::atomic<size_t> error{to};
        std::vector<size_t> sent;
        reportChange(error, to, [&](size_t e) { sent.push_back(e); });
        TEST_ASSERT_EQUAL_UINT32(1, sent.size());
        TEST_ASSERT_EQUAL_UINT32(to, sent[0]);
    }
}

void test_a_runaway_reported_before_the_change_is_sent_again_after_it() {
    // The thermocouple task latches and reports the runaway after the loop task stored the change and before it sends it.
    for (size_t to : {NONE, PRESSURE}) {
        std::atomic<size_t> error{RUNAWAY};
        std::vector<size_t> sent{RUNAWAY};
        reportChange(error, to, [&](size_t e) { sent.push_back(e); });
        TEST_ASSERT_EQUAL_UINT32(3, sent.size());
        TEST_ASSERT_EQUAL_UINT32(to, sent[1]);
        TEST_ASSERT_EQUAL_UINT32(RUNAWAY, sent[2]);
    }
}

void test_a_runaway_latched_during_the_send_is_sent_last() {
    std::atomic<size_t> error{NONE};
    std::vector<size_t> sent;
    reportChange(error, NONE, [&](size_t e) {
        if (sent.empty()) {
            error = RUNAWAY;
            sent.push_back(RUNAWAY); // its own report, ahead of the one being sent
        }
        sent.push_back(e);
    });
    TEST_ASSERT_EQUAL_UINT32(3, sent.size());
    TEST_ASSERT_EQUAL_UINT32(RUNAWAY, sent.back());
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_the_code_values_are_the_protocols);
    RUN_TEST(test_the_over_temperature_shutdown_is_held);
    RUN_TEST(test_the_zero_cross_fault_is_held);
    RUN_TEST(test_the_pressure_sensor_error_is_held);
    RUN_TEST(test_no_error_is_not_held);
    RUN_TEST(test_the_link_timeout_is_not_held);
    RUN_TEST(test_the_heater_rise_trip_is_held);
    RUN_TEST(test_only_the_temperature_zero_cross_and_heater_rise_faults_latch_until_a_restart);
    RUN_TEST(test_all_off_is_off);
    RUN_TEST(test_each_heater_demand_alone_counts);
    RUN_TEST(test_each_water_output_alone_counts);
    RUN_TEST(test_the_alt_relay_alone_is_stopped_under_each_held_error);
    RUN_TEST(test_a_setpoint_or_power_of_0_is_off);
    RUN_TEST(test_an_output_back_on_while_latched_is_stopped_again);
    RUN_TEST(test_a_pump_command_under_the_pressure_sensor_error_is_stopped_and_one_under_a_timeout_is_not);
    RUN_TEST(test_a_pressure_target_under_the_pressure_sensor_error_is_stopped_though_the_power_reads_0);
    RUN_TEST(test_a_setpoint_that_lands_after_the_trip_is_undone_at_the_next_loop_pass);
    RUN_TEST(test_the_zero_cross_fault_replaces_none_the_timeout_and_the_pressure_sensor_error);
    RUN_TEST(test_the_heater_rise_trip_latches_as_the_zero_cross_fault_does);
    RUN_TEST(test_a_latched_fault_stays_the_one_reported);
    RUN_TEST(test_a_runaway_latched_between_the_load_and_the_store_is_not_overwritten);
    RUN_TEST(test_a_timeout_cleared_between_the_load_and_the_store_is_tried_again);
    RUN_TEST(test_a_change_is_reported_once);
    RUN_TEST(test_a_runaway_reported_before_the_change_is_sent_again_after_it);
    RUN_TEST(test_a_runaway_latched_during_the_send_is_sent_last);
    return UNITY_END();
}
