// Pins when the module asks for the latest release (fork/lib/gm_update/src/UpdateCheckSchedule.h, #294): a few seconds
// after the network is up, a failed check retried sooner with a back-off, and the regular 30 minutes once a version is known.

#include <unity.h>

#include "UpdateCheckSchedule.h"

using namespace gm_update_check;

void setUp() {}
void tearDown() {}

void test_the_first_check_runs_a_few_seconds_after_the_network_is_up() {
    Schedule s;
    const uint32_t up = 12000;
    s.networkUp(up, false);
    TEST_ASSERT_FALSE(s.due(up));
    TEST_ASSERT_FALSE(s.due(up + FIRST_CHECK_DELAY_MS - 1));
    TEST_ASSERT_TRUE(s.due(up + FIRST_CHECK_DELAY_MS));
}

void test_a_found_version_waits_the_regular_interval() {
    Schedule s;
    s.networkUp(0, false);
    s.checked(6000, true);
    TEST_ASSERT_FALSE(s.due(6000 + REGULAR_INTERVAL_MS - 1));
    TEST_ASSERT_TRUE(s.due(6000 + REGULAR_INTERVAL_MS));
}

void test_a_failed_check_is_retried_with_a_back_off_up_to_the_regular_interval() {
    Schedule s;
    s.networkUp(0, false);
    const uint32_t expected[] = {30000, 60000, 120000, 240000, 480000, 960000, REGULAR_INTERVAL_MS, REGULAR_INTERVAL_MS};
    uint32_t now = FIRST_CHECK_DELAY_MS;
    for (uint32_t wait : expected) {
        TEST_ASSERT_TRUE(s.due(now));
        s.checked(now, false);
        TEST_ASSERT_EQUAL_UINT32(wait, s.waitMs());
        TEST_ASSERT_FALSE(s.due(now + wait - 1));
        now += wait;
    }
}

void test_the_release_is_known_within_two_minutes_when_the_first_two_checks_fail() {
    // The issue's bar: after a restart the release is known within a minute or two, with nothing pressed.
    Schedule s;
    s.networkUp(0, false);
    uint32_t now = 0;
    int checks = 0;
    while (checks < 3) {
        now += 1000;
        if (s.due(now)) {
            checks++;
            s.checked(now, checks == 3);
        }
    }
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(2 * 60 * 1000, now);
}

void test_success_resets_the_back_off() {
    Schedule s;
    s.networkUp(0, false);
    s.checked(5000, false);
    s.checked(35000, false);
    s.checked(95000, true);
    s.checked(95000 + REGULAR_INTERVAL_MS, false);
    TEST_ASSERT_EQUAL_UINT32(FIRST_RETRY_MS, s.waitMs());
}

void test_a_reconnect_without_a_version_checks_soon_and_starts_the_retries_over() {
    Schedule s;
    s.networkUp(0, false);
    for (uint32_t now = 5000; now < 2000000; now += s.waitMs()) {
        s.checked(now, false);
    }
    TEST_ASSERT_EQUAL_UINT32(REGULAR_INTERVAL_MS, s.waitMs());
    s.networkUp(3000000, false);
    TEST_ASSERT_TRUE(s.due(3000000 + FIRST_CHECK_DELAY_MS));
    s.checked(3000000 + FIRST_CHECK_DELAY_MS, false);
    TEST_ASSERT_EQUAL_UINT32(FIRST_RETRY_MS, s.waitMs());
}

void test_a_reconnect_with_a_version_keeps_the_regular_interval() {
    Schedule s;
    s.networkUp(0, false);
    s.checked(5000, true);
    s.networkUp(60000, true);
    TEST_ASSERT_FALSE(s.due(60000 + FIRST_CHECK_DELAY_MS));
    TEST_ASSERT_TRUE(s.due(5000 + REGULAR_INTERVAL_MS));
}

void test_a_refresh_checks_at_once() {
    Schedule s;
    s.networkUp(0, false);
    s.checked(5000, true);
    s.checkNow();
    TEST_ASSERT_TRUE(s.due(5001));
}

void test_millis_rolling_over_does_not_stall_or_hurry_the_check() {
    Schedule s;
    const uint32_t up = UINT32_MAX - 2000;
    s.networkUp(up, false);
    TEST_ASSERT_FALSE(s.due(up + 1000));
    TEST_ASSERT_FALSE(s.due(up + FIRST_CHECK_DELAY_MS - 1)); // wrapped past 0
    TEST_ASSERT_TRUE(s.due(up + FIRST_CHECK_DELAY_MS));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_the_first_check_runs_a_few_seconds_after_the_network_is_up);
    RUN_TEST(test_a_found_version_waits_the_regular_interval);
    RUN_TEST(test_a_failed_check_is_retried_with_a_back_off_up_to_the_regular_interval);
    RUN_TEST(test_the_release_is_known_within_two_minutes_when_the_first_two_checks_fail);
    RUN_TEST(test_success_resets_the_back_off);
    RUN_TEST(test_a_reconnect_without_a_version_checks_soon_and_starts_the_retries_over);
    RUN_TEST(test_a_reconnect_with_a_version_keeps_the_regular_interval);
    RUN_TEST(test_a_refresh_checks_at_once);
    RUN_TEST(test_millis_rolling_over_does_not_stall_or_hurry_the_check);
    return UNITY_END();
}
