// Pins when the drinks UI shows its clock while the machine is on (fork/display/IdleClock.h): after ten minutes without a
// touch and without anything running, until the touch that wakes it has ended.
#include <unity.h>

#include <IdleClock.h>

using namespace idle_clock;

void setUp() {}
void tearDown() {}

namespace {

constexpr uint32_t kMin = 60u * 1000u;

Input idleFor(uint32_t touchMs, uint32_t machineMs) {
    Input in;
    in.touchIdleMs = touchMs;
    in.machineIdleMs = machineMs;
    in.hasTime = true;
    return in;
}

void test_it_shows_ten_minutes_after_the_last_touch_and_the_last_run() {
    Tracker t;
    TEST_ASSERT_FALSE(t.update(idleFor(10 * kMin - 1, 30 * kMin)));
    TEST_ASSERT_FALSE(t.update(idleFor(30 * kMin, 10 * kMin - 1)));
    TEST_ASSERT_TRUE(t.update(idleFor(10 * kMin, 10 * kMin)));
}

void test_a_touch_ends_it_once_the_finger_is_up() {
    Tracker t;
    t.update(idleFor(11 * kMin, 11 * kMin));
    Input in = idleFor(0, 12 * kMin);
    in.touching = true;
    TEST_ASSERT_TRUE(t.update(in));
    in.touching = false;
    TEST_ASSERT_FALSE(t.update(in));
    in.touching = true; // the next touch is one of the screen's own
    TEST_ASSERT_FALSE(t.update(in));
}

void test_a_run_or_a_change_on_the_machine_ends_it() {
    Tracker t;
    t.update(idleFor(11 * kMin, 11 * kMin));
    TEST_ASSERT_FALSE(t.update(idleFor(12 * kMin, 0)));

    t.update(idleFor(11 * kMin, 11 * kMin));
    Input in = idleFor(20 * kMin, 20 * kMin);
    in.running = true;
    TEST_ASSERT_FALSE(t.update(in));
}

void test_without_a_time_it_stays_away() {
    Tracker t;
    Input in = idleFor(20 * kMin, 20 * kMin);
    in.hasTime = false;
    TEST_ASSERT_FALSE(t.update(in));
}

} // namespace

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_it_shows_ten_minutes_after_the_last_touch_and_the_last_run);
    RUN_TEST(test_a_touch_ends_it_once_the_finger_is_up);
    RUN_TEST(test_a_run_or_a_change_on_the_machine_ends_it);
    RUN_TEST(test_without_a_time_it_stays_away);
    return UNITY_END();
}
