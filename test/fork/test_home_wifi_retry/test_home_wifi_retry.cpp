// Pins when the display tries the home Wi-Fi again from its own access point (src/display/util/HomeWifiRetry.h).
#include <unity.h>

#include "../../../src/display/util/HomeWifiRetry.h"

void setUp() {}
void tearDown() {}

namespace {

using Action = HomeWifiRetry::Action;
constexpr uint32_t START = 0xFFFFF000U; // millis() wraps during the test

void expect(Action action, HomeWifiRetry &retry, uint32_t now, bool client = false, bool busy = false) {
    TEST_ASSERT_EQUAL_INT(static_cast<int>(action), static_cast<int>(retry.update(now, client, busy)));
}

void test_nothing_happens_without_an_access_point() {
    HomeWifiRetry retry;
    expect(Action::None, retry, HomeWifiRetry::CLIENT_INTERVAL_MS * 2);
}

void test_a_try_that_gets_no_answer_is_given_up_and_repeated() {
    HomeWifiRetry retry;
    retry.start(START);
    uint32_t t = START + HomeWifiRetry::FIRST_MS;
    expect(Action::None, retry, t - 1);
    expect(Action::Begin, retry, t);
    expect(Action::None, retry, t + HomeWifiRetry::TRY_MS - 1);
    t += HomeWifiRetry::TRY_MS;
    expect(Action::GiveUp, retry, t);
    expect(Action::None, retry, t + HomeWifiRetry::INTERVAL_MS - 1);
    expect(Action::Begin, retry, t + HomeWifiRetry::INTERVAL_MS);
}

void test_a_reported_failure_ends_the_try() {
    HomeWifiRetry retry;
    retry.start(START);
    retry.failed(START + 1); // of the join before the access point: no try runs yet
    const uint32_t t = START + HomeWifiRetry::FIRST_MS;
    expect(Action::Begin, retry, t);
    retry.failed(t + 3000);
    expect(Action::None, retry, t + HomeWifiRetry::TRY_MS);
    expect(Action::Begin, retry, t + 3000 + HomeWifiRetry::INTERVAL_MS);
}

void test_a_client_makes_the_tries_rarer_but_not_the_first() {
    HomeWifiRetry retry;
    retry.start(START);
    const uint32_t t = START + HomeWifiRetry::FIRST_MS;
    expect(Action::Begin, retry, t, true);
    retry.failed(t);
    expect(Action::None, retry, t + HomeWifiRetry::INTERVAL_MS, true);
    expect(Action::Begin, retry, t + HomeWifiRetry::CLIENT_INTERVAL_MS, true);
}

void test_a_busy_machine_delays_the_try() {
    HomeWifiRetry retry;
    retry.start(START);
    const uint32_t t = START + HomeWifiRetry::FIRST_MS;
    expect(Action::None, retry, t + 5000, false, true);
    expect(Action::Begin, retry, t + 5001);
}

void test_no_try_after_the_home_wifi_is_joined() {
    HomeWifiRetry retry;
    retry.start(START);
    expect(Action::Begin, retry, START + HomeWifiRetry::FIRST_MS);
    retry.stop();
    expect(Action::None, retry, START + HomeWifiRetry::CLIENT_INTERVAL_MS * 2);
}

void test_a_lost_home_wifi_is_given_up_after_the_wait() {
    HomeWifiLoss loss;
    TEST_ASSERT_FALSE(loss.isLost(START - 1, true, false));
    TEST_ASSERT_FALSE(loss.isLost(START, false, false));
    TEST_ASSERT_FALSE(loss.isLost(START + HomeWifiLoss::WAIT_MS - 1, false, false));
    TEST_ASSERT_TRUE(loss.isLost(START + HomeWifiLoss::WAIT_MS, false, false));
    TEST_ASSERT_FALSE(loss.isLost(START + HomeWifiLoss::WAIT_MS + 1, false, false)); // once a loss
}

void test_a_short_drop_starts_the_wait_anew() {
    HomeWifiLoss loss;
    loss.isLost(START, false, false);
    TEST_ASSERT_FALSE(loss.isLost(START + HomeWifiLoss::WAIT_MS - 1, true, false));
    const uint32_t t = START + HomeWifiLoss::WAIT_MS;
    TEST_ASSERT_FALSE(loss.isLost(t, false, false));
    TEST_ASSERT_FALSE(loss.isLost(t + HomeWifiLoss::WAIT_MS - 1, false, false));
    TEST_ASSERT_TRUE(loss.isLost(t + HomeWifiLoss::WAIT_MS, false, false));
}

void test_a_busy_machine_delays_giving_up() {
    HomeWifiLoss loss;
    loss.isLost(START, false, true);
    TEST_ASSERT_FALSE(loss.isLost(START + HomeWifiLoss::WAIT_MS, false, true));
    TEST_ASSERT_TRUE(loss.isLost(START + HomeWifiLoss::WAIT_MS + 1, false, false));
}

} // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_nothing_happens_without_an_access_point);
    RUN_TEST(test_a_try_that_gets_no_answer_is_given_up_and_repeated);
    RUN_TEST(test_a_reported_failure_ends_the_try);
    RUN_TEST(test_a_client_makes_the_tries_rarer_but_not_the_first);
    RUN_TEST(test_a_busy_machine_delays_the_try);
    RUN_TEST(test_no_try_after_the_home_wifi_is_joined);
    RUN_TEST(test_a_lost_home_wifi_is_given_up_after_the_wait);
    RUN_TEST(test_a_short_drop_starts_the_wait_anew);
    RUN_TEST(test_a_busy_machine_delays_giving_up);
    return UNITY_END();
}
