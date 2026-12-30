// Pins when the display tries the home Wi-Fi again from its own access point (src/display/util/HomeWifiRetry.h).
#include <unity.h>

#include "../../../src/display/util/HomeWifiRetry.h"

void setUp() {}
void tearDown() {}

namespace {

using Action = HomeWifiRetry::Action;
constexpr uint32_t START = 0xFFFFF000U; // millis() wraps during the test

void expect(Action action, HomeWifiRetry &retry, uint32_t now, bool client = false, bool busy = false, bool answered = false) {
    TEST_ASSERT_EQUAL_INT(static_cast<int>(action), static_cast<int>(retry.update(now, client, busy, answered)));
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

// Joins at t and answers each question as `answers` says; returns the time of the last call.
uint32_t join(HomeWifiRetry &retry, uint32_t t, const char *answers, Action end) {
    retry.joined(t);
    expect(Action::Ask, retry, t);
    for (const char *answer = answers; *answer != 0; answer++) {
        expect(Action::None, retry, t + HomeWifiRetry::ASK_MS - 1, false, false, true);
        t += HomeWifiRetry::ASK_MS;
        expect(answer[1] != 0 ? Action::Ask : end, retry, t, false, false, *answer == '+');
    }
    return t;
}

void test_the_home_wifi_is_accepted_after_most_answers() {
    HomeWifiRetry retry;
    retry.start(START);
    uint32_t t = START + HomeWifiRetry::FIRST_MS;
    expect(Action::Begin, retry, t);
    t = join(retry, t + HomeWifiRetry::TRY_MS - 1, "+-++++-+++", Action::Accept); // the answers may outlast the try
    TEST_ASSERT_FALSE(retry.isTrying());
    expect(Action::None, retry, t + HomeWifiRetry::UNUSABLE_INTERVAL_MS);
}

void test_a_home_wifi_without_answers_is_given_up_and_tried_again_later() {
    HomeWifiRetry retry;
    retry.start(START);
    uint32_t t = START + HomeWifiRetry::FIRST_MS;
    expect(Action::Begin, retry, t);
    t = join(retry, t + 2000, "+-+--", Action::GiveUp);
    TEST_ASSERT_FALSE(retry.isTrying());
    expect(Action::None, retry, t + HomeWifiRetry::UNUSABLE_INTERVAL_MS - 1);
    expect(Action::Begin, retry, t + HomeWifiRetry::UNUSABLE_INTERVAL_MS);
}

void test_a_home_wifi_that_drops_during_the_questions_is_tried_again_later() {
    HomeWifiRetry retry;
    retry.start(START);
    const uint32_t t = START + HomeWifiRetry::FIRST_MS;
    expect(Action::Begin, retry, t);
    retry.joined(t + 2000);
    retry.failed(t + 4000);
    expect(Action::None, retry, t + 4000 + HomeWifiRetry::UNUSABLE_INTERVAL_MS - 1);
    expect(Action::Begin, retry, t + 4000 + HomeWifiRetry::UNUSABLE_INTERVAL_MS);
}

void test_a_process_holds_the_questions_up() {
    HomeWifiRetry retry;
    retry.start(START);
    uint32_t t = START + HomeWifiRetry::FIRST_MS;
    expect(Action::Begin, retry, t);
    retry.joined(t);
    expect(Action::Ask, retry, t);
    for (int i = 0; i < 30; i++)
        expect(Action::None, retry, t += HomeWifiRetry::ASK_MS, false, true, true);
    for (int i = 0; i < 3; i++) // the question before the process counts neither as a miss nor as an answer
        expect(Action::Ask, retry, t += HomeWifiRetry::ASK_MS);
    expect(Action::GiveUp, retry, t + HomeWifiRetry::ASK_MS);
}

void test_the_first_try_waits_when_the_home_wifi_did_not_answer() {
    HomeWifiRetry retry;
    retry.start(START, true);
    expect(Action::None, retry, START + HomeWifiRetry::UNUSABLE_INTERVAL_MS - 1);
    expect(Action::Begin, retry, START + HomeWifiRetry::UNUSABLE_INTERVAL_MS);
}

// Asks `count` times and has every `nth` question answered (0: none). The first call only asks.
bool unusableAfter(HomeWifiUse &use, uint32_t &t, int count, int nth) {
    for (int i = 0; i < count; i++) {
        t += HomeWifiUse::ASK_MS;
        TEST_ASSERT_TRUE(use.shouldAsk(t, nth != 0 && i % nth == 0, false));
    }
    return use.isUnusable();
}

void test_a_home_wifi_without_answers_is_unusable_after_three_minutes() {
    HomeWifiUse use;
    uint32_t t = START;
    use.start(t);
    TEST_ASSERT_FALSE(unusableAfter(use, t, HomeWifiUse::WINDOW, 0));
    TEST_ASSERT_TRUE(unusableAfter(use, t, 1, 0));
    use.start(t);
    TEST_ASSERT_FALSE(use.isUnusable());
}

void test_a_weak_home_wifi_stays_and_a_hopeless_one_does_not() {
    HomeWifiUse use;
    uint32_t t = START;
    use.start(t);
    TEST_ASSERT_FALSE(unusableAfter(use, t, 200, 3));
    TEST_ASSERT_TRUE(unusableAfter(use, t, 200, 6));
    TEST_ASSERT_FALSE(unusableAfter(use, t, HomeWifiUse::MIN_ANSWERS, 1)); // it works again
}

void test_questions_during_a_process_do_not_count() {
    HomeWifiUse use;
    uint32_t t = START;
    use.start(t);
    unusableAfter(use, t, HomeWifiUse::WINDOW, 0);
    for (int i = 0; i < 100; i++)
        TEST_ASSERT_FALSE(use.shouldAsk(t += 1000, false, true));
    TEST_ASSERT_FALSE(use.shouldAsk(t + HomeWifiUse::ASK_MS - 1, false, false));
    TEST_ASSERT_FALSE(unusableAfter(use, t, 1, 0)); // the question from before the process is void
    TEST_ASSERT_TRUE(unusableAfter(use, t, 1, 0));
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
    RUN_TEST(test_the_home_wifi_is_accepted_after_most_answers);
    RUN_TEST(test_a_home_wifi_without_answers_is_given_up_and_tried_again_later);
    RUN_TEST(test_a_home_wifi_that_drops_during_the_questions_is_tried_again_later);
    RUN_TEST(test_a_process_holds_the_questions_up);
    RUN_TEST(test_the_first_try_waits_when_the_home_wifi_did_not_answer);
    RUN_TEST(test_a_home_wifi_without_answers_is_unusable_after_three_minutes);
    RUN_TEST(test_a_weak_home_wifi_stays_and_a_hopeless_one_does_not);
    RUN_TEST(test_questions_during_a_process_do_not_count);
    RUN_TEST(test_a_lost_home_wifi_is_given_up_after_the_wait);
    RUN_TEST(test_a_short_drop_starts_the_wait_anew);
    RUN_TEST(test_a_busy_machine_delays_giving_up);
    return UNITY_END();
}
