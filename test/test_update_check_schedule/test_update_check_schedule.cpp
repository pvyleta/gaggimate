// When the display checks for a new release: pio test -e native -f test_update_check_schedule.

#include <unity.h>

#include "display/plugins/UpdateCheckSchedule.h"

void setUp() {}
void tearDown() {}

void test_the_first_check_runs_shortly_after_the_network_is_up() {
    UpdateCheckSchedule s;
    const uint32_t up = 12000;
    s.networkUp(up, false);
    TEST_ASSERT_FALSE(s.due(up));
    TEST_ASSERT_FALSE(s.due(up + UPDATE_CHECK_FIRST_DELAY - 1));
    TEST_ASSERT_TRUE(s.due(up + UPDATE_CHECK_FIRST_DELAY));
}

void test_a_found_version_waits_the_regular_interval() {
    UpdateCheckSchedule s;
    s.networkUp(0, false);
    s.checked(6000, true);
    TEST_ASSERT_FALSE(s.due(6000 + UPDATE_CHECK_INTERVAL - 1));
    TEST_ASSERT_TRUE(s.due(6000 + UPDATE_CHECK_INTERVAL));
}

void test_a_failed_check_is_retried_with_a_back_off_up_to_the_regular_interval() {
    UpdateCheckSchedule s;
    s.networkUp(0, false);
    const uint32_t expected[] = {30000, 60000, 120000, 240000, 480000, 960000, UPDATE_CHECK_INTERVAL, UPDATE_CHECK_INTERVAL};
    uint32_t now = UPDATE_CHECK_FIRST_DELAY;
    for (uint32_t wait : expected) {
        TEST_ASSERT_TRUE(s.due(now));
        s.checked(now, false);
        TEST_ASSERT_EQUAL_UINT32(wait, s.waitMs());
        TEST_ASSERT_FALSE(s.due(now + wait - 1));
        now += wait;
    }
}

void test_a_found_version_resets_the_back_off() {
    UpdateCheckSchedule s;
    s.networkUp(0, false);
    s.checked(5000, false);
    s.checked(35000, false);
    s.checked(95000, true);
    s.checked(95000 + UPDATE_CHECK_INTERVAL, false);
    TEST_ASSERT_EQUAL_UINT32(UPDATE_CHECK_FIRST_RETRY, s.waitMs());
}

void test_a_reconnect_without_a_version_checks_soon_and_starts_the_back_off_over() {
    UpdateCheckSchedule s;
    s.networkUp(0, false);
    for (uint32_t now = 5000; now < 2000000; now += s.waitMs()) {
        s.checked(now, false);
    }
    TEST_ASSERT_EQUAL_UINT32(UPDATE_CHECK_INTERVAL, s.waitMs());
    s.networkUp(3000000, false);
    TEST_ASSERT_TRUE(s.due(3000000 + UPDATE_CHECK_FIRST_DELAY));
    s.checked(3000000 + UPDATE_CHECK_FIRST_DELAY, false);
    TEST_ASSERT_EQUAL_UINT32(UPDATE_CHECK_FIRST_RETRY, s.waitMs());
}

void test_a_reconnect_with_a_version_keeps_the_regular_interval() {
    UpdateCheckSchedule s;
    s.networkUp(0, false);
    s.checked(5000, true);
    s.networkUp(60000, true);
    TEST_ASSERT_FALSE(s.due(60000 + UPDATE_CHECK_FIRST_DELAY));
    TEST_ASSERT_TRUE(s.due(5000 + UPDATE_CHECK_INTERVAL));
}

void test_a_refresh_checks_at_once() {
    UpdateCheckSchedule s;
    s.networkUp(0, false);
    s.checked(5000, true);
    s.checkNow();
    TEST_ASSERT_TRUE(s.due(5001));
}

void test_millis_rolling_over_neither_stalls_nor_hurries_the_check() {
    UpdateCheckSchedule s;
    const uint32_t up = UINT32_MAX - 2000;
    s.networkUp(up, false);
    TEST_ASSERT_FALSE(s.due(up + 1000));
    TEST_ASSERT_FALSE(s.due(up + UPDATE_CHECK_FIRST_DELAY - 1));
    TEST_ASSERT_TRUE(s.due(up + UPDATE_CHECK_FIRST_DELAY));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_the_first_check_runs_shortly_after_the_network_is_up);
    RUN_TEST(test_a_found_version_waits_the_regular_interval);
    RUN_TEST(test_a_failed_check_is_retried_with_a_back_off_up_to_the_regular_interval);
    RUN_TEST(test_a_found_version_resets_the_back_off);
    RUN_TEST(test_a_reconnect_without_a_version_checks_soon_and_starts_the_back_off_over);
    RUN_TEST(test_a_reconnect_with_a_version_keeps_the_regular_interval);
    RUN_TEST(test_a_refresh_checks_at_once);
    RUN_TEST(test_millis_rolling_over_neither_stalls_nor_hurries_the_check);
    return UNITY_END();
}
