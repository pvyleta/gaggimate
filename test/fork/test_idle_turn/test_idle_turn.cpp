// Pins when serving the web page waits for the idle task (src/display/util/IdleTurn.h).
#include <unity.h>

#include <display/util/IdleTurn.h>

void setUp() {}
void tearDown() {}

static uint32_t clockMs;
static uint32_t slept;

static void wait(const IdleTurn &turn) {
    slept = 0;
    turn.wait([] { return clockMs; },
              [] {
                  clockMs++;
                  slept++;
              });
}

void test_no_wait_while_the_idle_task_gets_its_turns() {
    IdleTurn turn;
    turn.taken(1000);
    clockMs = 1000 + IdleTurn::OVERDUE_MS;
    wait(turn);
    TEST_ASSERT_EQUAL_UINT32(0, slept);
}

void test_an_overdue_turn_ends_the_wait_when_it_comes() {
    IdleTurn turn;
    turn.taken(1000);
    clockMs = 1000 + IdleTurn::OVERDUE_MS + 1;
    slept = 0;
    turn.wait([] { return clockMs; },
              [&turn] {
                  clockMs++;
                  if (++slept == 7)
                      turn.taken(clockMs);
              });
    TEST_ASSERT_EQUAL_UINT32(7, slept);
}

void test_the_wait_ends_without_a_turn() {
    IdleTurn turn;
    turn.taken(0);
    clockMs = 10000;
    wait(turn);
    TEST_ASSERT_EQUAL_UINT32(IdleTurn::MAX_WAIT_MS, slept);
}

void test_the_clock_may_wrap() {
    IdleTurn turn;
    turn.taken(UINT32_MAX - 10);
    clockMs = 20;
    wait(turn);
    TEST_ASSERT_EQUAL_UINT32(0, slept);
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_no_wait_while_the_idle_task_gets_its_turns);
    RUN_TEST(test_an_overdue_turn_ends_the_wait_when_it_comes);
    RUN_TEST(test_the_wait_ends_without_a_turn);
    RUN_TEST(test_the_clock_may_wrap);
    return UNITY_END();
}
