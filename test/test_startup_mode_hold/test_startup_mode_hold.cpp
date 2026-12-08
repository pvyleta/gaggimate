// T-35: the module holds the modes it chooses on its own (the startup mode, the auto-wakeup's Brew) until its start-up update
// check has decided, so that the check finds the machine in Standby (src/display/core/StartupModeHold.h, STM32-PORT.md 13.9).
#include <unity.h>

#include "../../src/display/core/StartupModeHold.h"

void setUp() {}
void tearDown() {}

namespace {

constexpr bool CHECKING = true;
constexpr bool DECIDED = false;
constexpr int NONE = StartupModeHold::NONE;

} // namespace

void test_nothing_is_held_once_the_check_has_decided() {
    StartupModeHold hold;
    TEST_ASSERT_FALSE(hold.request(MODE_BREW, DECIDED, 1000));
    TEST_ASSERT_FALSE(hold.holding());
    TEST_ASSERT_EQUAL_INT(NONE, hold.poll(DECIDED, 1000));
}

void test_standby_is_never_held() {
    StartupModeHold hold;
    TEST_ASSERT_FALSE(hold.request(MODE_STANDBY, CHECKING, 1000));
    TEST_ASSERT_FALSE(hold.request(NONE, CHECKING, 1000));
    TEST_ASSERT_FALSE(hold.holding());
}

void test_held_until_the_check_decides() {
    StartupModeHold hold;
    TEST_ASSERT_TRUE(hold.request(MODE_BREW, CHECKING, 1000));
    TEST_ASSERT_TRUE(hold.holding());
    TEST_ASSERT_EQUAL_INT(NONE, hold.poll(CHECKING, 1000));
    TEST_ASSERT_EQUAL_INT(NONE, hold.poll(CHECKING, 1000 + StartupModeHold::LIMIT_MS - 1));
    TEST_ASSERT_EQUAL_INT(MODE_BREW, hold.poll(DECIDED, 1500));
    TEST_ASSERT_FALSE(hold.holding());
    TEST_ASSERT_EQUAL_INT(NONE, hold.poll(DECIDED, 1600)); // once
}

void test_the_time_limit_releases_a_stuck_check() {
    StartupModeHold hold;
    TEST_ASSERT_TRUE(hold.request(MODE_BREW, CHECKING, 1000));
    TEST_ASSERT_EQUAL_INT(MODE_BREW, hold.poll(CHECKING, 1000 + StartupModeHold::LIMIT_MS));
    TEST_ASSERT_FALSE(hold.holding());
}

void test_the_time_limit_survives_the_millis_wrap() {
    StartupModeHold hold;
    const uint32_t start = 0xFFFFFFFFu - 10000u;
    TEST_ASSERT_TRUE(hold.request(MODE_BREW, CHECKING, start));
    TEST_ASSERT_EQUAL_INT(NONE, hold.poll(CHECKING, start + 20000u)); // wrapped, 20 s on
    TEST_ASSERT_EQUAL_INT(MODE_BREW, hold.poll(CHECKING, start + StartupModeHold::LIMIT_MS));
}

void test_a_second_request_keeps_the_first_time_limit() {
    StartupModeHold hold;
    TEST_ASSERT_TRUE(hold.request(MODE_BREW, CHECKING, 1000));
    TEST_ASSERT_TRUE(hold.request(MODE_STEAM, CHECKING, 50000)); // the latest wins
    TEST_ASSERT_EQUAL_INT(MODE_STEAM, hold.poll(CHECKING, 1000 + StartupModeHold::LIMIT_MS));
}

void test_the_owners_choice_wins() {
    StartupModeHold hold;
    TEST_ASSERT_TRUE(hold.request(MODE_BREW, CHECKING, 1000));
    hold.onModeChange(MODE_STEAM); // the owner pressed Steam during the hold
    TEST_ASSERT_FALSE(hold.holding());
    TEST_ASSERT_EQUAL_INT(NONE, hold.poll(DECIDED, 2000));

    TEST_ASSERT_TRUE(hold.request(MODE_BREW, CHECKING, 3000));
    hold.onModeChange(MODE_BREW); // Brew, then Standby again: Standby stays
    hold.onModeChange(MODE_STANDBY);
    TEST_ASSERT_EQUAL_INT(NONE, hold.poll(DECIDED, 4000));
}

void test_standby_changes_keep_the_hold() {
    // The update resets the controller, the link drops, and Controller::onConnectionChanged() sets Standby again.
    StartupModeHold hold;
    TEST_ASSERT_TRUE(hold.request(MODE_BREW, CHECKING, 1000));
    hold.onModeChange(MODE_STANDBY);
    TEST_ASSERT_TRUE(hold.holding());
    TEST_ASSERT_EQUAL_INT(MODE_BREW, hold.poll(DECIDED, 2000));
}

void test_drop() {
    StartupModeHold hold;
    TEST_ASSERT_FALSE(hold.drop());
    TEST_ASSERT_TRUE(hold.request(MODE_BREW, CHECKING, 1000));
    TEST_ASSERT_TRUE(hold.drop());
    TEST_ASSERT_FALSE(hold.holding());
    TEST_ASSERT_EQUAL_INT(NONE, hold.poll(DECIDED, 2000));
    // A new hold after a drop gets a new time limit.
    TEST_ASSERT_TRUE(hold.request(MODE_BREW, CHECKING, 100000));
    TEST_ASSERT_EQUAL_INT(NONE, hold.poll(CHECKING, 100000 + StartupModeHold::LIMIT_MS - 1));
    TEST_ASSERT_EQUAL_INT(MODE_BREW, hold.poll(CHECKING, 100000 + StartupModeHold::LIMIT_MS));
}

void test_the_release_does_not_drop_itself() {
    // loop() polls, then calls Controller::setMode(), whose "controller:mode:change" reaches onModeChange(): nothing is left.
    StartupModeHold hold;
    TEST_ASSERT_TRUE(hold.request(MODE_BREW, CHECKING, 1000));
    const int mode = hold.poll(DECIDED, 2000);
    hold.onModeChange(mode);
    TEST_ASSERT_EQUAL_INT(MODE_BREW, mode);
    TEST_ASSERT_FALSE(hold.holding());
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_nothing_is_held_once_the_check_has_decided);
    RUN_TEST(test_standby_is_never_held);
    RUN_TEST(test_held_until_the_check_decides);
    RUN_TEST(test_the_time_limit_releases_a_stuck_check);
    RUN_TEST(test_the_time_limit_survives_the_millis_wrap);
    RUN_TEST(test_a_second_request_keeps_the_first_time_limit);
    RUN_TEST(test_the_owners_choice_wins);
    RUN_TEST(test_standby_changes_keep_the_hold);
    RUN_TEST(test_drop);
    RUN_TEST(test_the_release_does_not_drop_itself);
    return UNITY_END();
}
