// Pins when the drinks UI's start screen gives way to the next screen (fork/display/StartScreen.h, #547).
#include <unity.h>

#include <StartScreen.h>

using namespace start_screen;

void setUp() {}
void tearDown() {}

namespace {

void test_a_start_ends_once_the_controller_is_ready_and_checked() {
    Tracker t;
    Input in;
    TEST_ASSERT_TRUE(t.update(0, in));
    TEST_ASSERT_EQUAL(1, t.parts());
    in.network = true;
    TEST_ASSERT_TRUE(t.update(3000, in));
    TEST_ASSERT_EQUAL(2, t.parts());
    in.ready = in.checking = true;
    TEST_ASSERT_TRUE(t.update(4000, in));
    TEST_ASSERT_EQUAL(3, t.parts());
    TEST_ASSERT_TRUE(t.update(5000, in));
    in.checking = false;
    TEST_ASSERT_TRUE(t.update(5100, in));
    TEST_ASSERT_TRUE(t.update(5100 + kSettleMs - 1, in));
    TEST_ASSERT_FALSE(t.update(5100 + kSettleMs, in));
    TEST_ASSERT_FALSE(t.updating());
}

void test_it_never_comes_back() {
    Tracker t;
    Input in;
    in.ready = true;
    t.update(0, in);
    TEST_ASSERT_FALSE(t.update(kSettleMs, in));
    in.ready = false;
    TEST_ASSERT_FALSE(t.update(10000, in));
    in.updating = true;
    TEST_ASSERT_FALSE(t.update(20000, in));
}

void test_an_update_and_the_restart_after_it_keep_it() {
    Tracker t;
    Input in;
    in.ready = in.checking = true;
    TEST_ASSERT_TRUE(t.update(0, in));
    in.updating = true;
    in.ready = false;
    TEST_ASSERT_TRUE(t.update(60000, in));
    TEST_ASSERT_TRUE(t.updating());
    in.updating = false;
    in.noAnswer = true; // its reset drops the link
    TEST_ASSERT_TRUE(t.update(61000, in));
    TEST_ASSERT_EQUAL(2, t.parts());
    in.noAnswer = false;
    in.ready = true;
    TEST_ASSERT_TRUE(t.update(65000, in));
    in.checking = false;
    TEST_ASSERT_TRUE(t.update(66000, in));
    TEST_ASSERT_FALSE(t.update(66000 + kSettleMs, in));
}

void test_a_controller_that_stays_away_after_its_update_ends_it() {
    Tracker t;
    Input in;
    in.updating = true;
    t.update(1000, in);
    in.updating = false;
    in.noAnswer = in.checking = true;
    TEST_ASSERT_TRUE(t.update(1000 + kRestartMs - 1, in));
    t.update(1000 + kRestartMs, in);
    TEST_ASSERT_FALSE(t.update(1000 + kRestartMs + kSettleMs, in));
}

void test_a_check_that_does_not_end_does_not_hold_it() {
    Tracker t;
    Input in;
    in.ready = in.checking = true;
    TEST_ASSERT_TRUE(t.update(500, in));
    TEST_ASSERT_TRUE(t.update(500 + kCheckMs - 1, in));
    t.update(500 + kCheckMs, in);
    TEST_ASSERT_FALSE(t.update(500 + kCheckMs + kSettleMs, in));
}

void test_no_controller_ends_it() {
    Tracker t;
    Input in;
    in.checking = true;
    TEST_ASSERT_TRUE(t.update(9000, in));
    in.noAnswer = true;
    t.update(10000, in);
    TEST_ASSERT_FALSE(t.update(10000 + kSettleMs, in));
    TEST_ASSERT_EQUAL(1, t.parts());
}

void test_a_fault_or_a_shot_ends_it_at_once() {
    Tracker fault, shot;
    Input in;
    in.fault = in.checking = true;
    TEST_ASSERT_FALSE(fault.update(0, in));
    in = Input();
    in.ready = in.busy = in.checking = true;
    TEST_ASSERT_FALSE(shot.update(0, in));
}

void test_only_the_welcome_waits_for_the_network() {
    Tracker welcome, later;
    Input in;
    in.ready = true;
    later.update(0, in);
    TEST_ASSERT_FALSE(later.update(kSettleMs, in));
    in.welcome = true;
    TEST_ASSERT_TRUE(welcome.update(0, in));
    TEST_ASSERT_EQUAL(2, welcome.parts());
    TEST_ASSERT_TRUE(welcome.update(30000, in));
    in.network = true;
    welcome.update(30100, in);
    TEST_ASSERT_FALSE(welcome.update(30100 + kSettleMs, in));
}

void test_a_welcome_still_waiting_after_an_update_says_starting() {
    Tracker t;
    Input in;
    in.welcome = in.updating = true;
    TEST_ASSERT_TRUE(t.update(0, in));
    TEST_ASSERT_TRUE(t.updating());
    in.updating = false;
    in.ready = true;
    TEST_ASSERT_TRUE(t.update(1000, in));
    TEST_ASSERT_FALSE(t.updating());
}

void test_standby_waits_for_the_time() {
    Tracker t;
    Input in;
    in.ready = in.checking = in.noClock = true;
    TEST_ASSERT_TRUE(t.update(0, in));
    TEST_ASSERT_FALSE(t.waitsForClock());
    in.checking = false;
    TEST_ASSERT_TRUE(t.update(9000, in));
    TEST_ASSERT_TRUE(t.waitsForClock());
    TEST_ASSERT_TRUE(t.update(12000, in));
    in.noClock = false;
    TEST_ASSERT_TRUE(t.update(12100, in));
    TEST_ASSERT_FALSE(t.waitsForClock());
    TEST_ASSERT_FALSE(t.update(12100 + kSettleMs, in));
}

void test_a_time_that_does_not_come_does_not_hold_it() {
    Tracker t;
    Input in;
    in.ready = in.noClock = true;
    TEST_ASSERT_TRUE(t.update(1000, in));
    TEST_ASSERT_TRUE(t.update(1000 + kClockMs - 1, in));
    t.update(1000 + kClockMs, in);
    TEST_ASSERT_FALSE(t.waitsForClock());
    TEST_ASSERT_FALSE(t.update(1000 + kClockMs + kSettleMs, in));
}

void test_a_missing_controller_does_not_wait_for_the_time() {
    Tracker t;
    Input in;
    in.noAnswer = in.noClock = true;
    t.update(0, in);
    TEST_ASSERT_FALSE(t.update(kSettleMs, in));
}

} // namespace

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_a_start_ends_once_the_controller_is_ready_and_checked);
    RUN_TEST(test_it_never_comes_back);
    RUN_TEST(test_an_update_and_the_restart_after_it_keep_it);
    RUN_TEST(test_a_controller_that_stays_away_after_its_update_ends_it);
    RUN_TEST(test_a_check_that_does_not_end_does_not_hold_it);
    RUN_TEST(test_no_controller_ends_it);
    RUN_TEST(test_a_fault_or_a_shot_ends_it_at_once);
    RUN_TEST(test_only_the_welcome_waits_for_the_network);
    RUN_TEST(test_a_welcome_still_waiting_after_an_update_says_starting);
    RUN_TEST(test_standby_waits_for_the_time);
    RUN_TEST(test_a_time_that_does_not_come_does_not_hold_it);
    RUN_TEST(test_a_missing_controller_does_not_wait_for_the_time);
    return UNITY_END();
}
