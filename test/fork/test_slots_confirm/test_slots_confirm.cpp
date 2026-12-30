// Unit tests: when a trial image of the controller may confirm itself (fork/stm32/lib/runtime/src/gm_slots_confirm_logic.h;
// firmware-update.md 6), which GmControllerHooks::slotConfirmReady() asks on every loop pass of a slot build. Each condition
// alone keeps it from confirming, and a message from the module counts for 5 s exactly.
// Host-side, no FreeRTOS or Arduino runtime: pio test -e native -f fork/test_slots_confirm.

#include <unity.h>

#include <climits>
#include <stddef.h>

#include <GaggiMateComm.h>
#include <gm_slots_confirm_logic.h>

using gm_slots::confirmReady;

namespace {

constexpr unsigned long NOW = 70000; // past gm_slots_poll()'s 60 s
constexpr unsigned long FRESH = NOW - 1000;

} // namespace

void setUp() {}
void tearDown() {}

void test_linked_idle_and_pinged_confirms() { TEST_ASSERT_TRUE(confirmReady(true, ERROR_CODE_NONE, FRESH, NOW, 0.0f, false)); }

void test_the_ping_window_is_5000_ms() {
    TEST_ASSERT_EQUAL_UINT32(5000, gm_slots::PING_FRESH_MS);
    TEST_ASSERT_TRUE(confirmReady(true, ERROR_CODE_NONE, NOW - 5000, NOW, 0.0f, false));
    TEST_ASSERT_FALSE(confirmReady(true, ERROR_CODE_NONE, NOW - 5001, NOW, 0.0f, false));
    TEST_ASSERT_TRUE(confirmReady(true, ERROR_CODE_NONE, NOW, NOW, 0.0f, false)); // a message this millisecond
}

void test_no_message_since_boot_does_not_confirm() {
    // A reconnect resets lastPingTime but not the module's last message, which stays 0 until the module sends one. Within
    // the first 5 s of millis() a 0 would otherwise look fresh.
    TEST_ASSERT_FALSE(confirmReady(true, ERROR_CODE_NONE, 0, NOW, 0.0f, false));
    TEST_ASSERT_FALSE(confirmReady(true, ERROR_CODE_NONE, 0, 4000, 0.0f, false));
}

void test_a_message_newer_than_the_clock_reading_does_not_confirm() {
    // The message landed after `now` was read: it counts only at the next pass.
    TEST_ASSERT_FALSE(confirmReady(true, ERROR_CODE_NONE, NOW + 1, NOW, 0.0f, false));
    // Across millis()' wrap after 49.7 days the unsigned difference alone would call a message from just before the wrap
    // 4 s old; it does not count, and the module's next ping, 2 s later, does.
    TEST_ASSERT_FALSE(confirmReady(true, ERROR_CODE_NONE, ULONG_MAX - 3000, 1000, 0.0f, false));
}

void test_an_error_does_not_confirm() {
    TEST_ASSERT_FALSE(confirmReady(true, ERROR_CODE_RUNAWAY, FRESH, NOW, 0.0f, false));
    TEST_ASSERT_FALSE(confirmReady(true, ERROR_CODE_TIMEOUT, FRESH, NOW, 0.0f, false));
    TEST_ASSERT_FALSE(confirmReady(true, ERROR_CODE_ZERO_CROSS, FRESH, NOW, 0.0f, false));
    TEST_ASSERT_FALSE(confirmReady(true, ERROR_CODE_PRESSURE_SENSOR, FRESH, NOW, 0.0f, false));
}

void test_the_pump_on_does_not_confirm() {
    TEST_ASSERT_FALSE(confirmReady(true, ERROR_CODE_NONE, FRESH, NOW, 0.1f, false));
    TEST_ASSERT_FALSE(confirmReady(true, ERROR_CODE_NONE, FRESH, NOW, 100.0f, false));
}

void test_the_valve_open_does_not_confirm() { TEST_ASSERT_FALSE(confirmReady(true, ERROR_CODE_NONE, FRESH, NOW, 0.0f, true)); }

void test_not_linked_does_not_confirm() { TEST_ASSERT_FALSE(confirmReady(false, ERROR_CODE_NONE, FRESH, NOW, 0.0f, false)); }

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_linked_idle_and_pinged_confirms);
    RUN_TEST(test_the_ping_window_is_5000_ms);
    RUN_TEST(test_no_message_since_boot_does_not_confirm);
    RUN_TEST(test_a_message_newer_than_the_clock_reading_does_not_confirm);
    RUN_TEST(test_an_error_does_not_confirm);
    RUN_TEST(test_the_pump_on_does_not_confirm);
    RUN_TEST(test_the_valve_open_does_not_confirm);
    RUN_TEST(test_not_linked_does_not_confirm);
    return UNITY_END();
}
