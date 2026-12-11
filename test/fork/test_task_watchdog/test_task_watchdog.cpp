// Unit tests: the decisions of the STM32 task watchdog (fork/stm32/lib/runtime/src/gm_task_watchdog_logic.h).
// Host-side, no FreeRTOS or Arduino runtime: pio test -e native -f fork/test_task_watchdog.

#include <unity.h>

#include <gm_task_watchdog_logic.cpp> // the code under test, built into this test program
#include <gm_task_watchdog_logic.h>

using namespace task_watchdog;

namespace {

constexpr uint8_t NONE = TASK_COUNT;

// Every slot marked at `tick`.
void markAll(uint32_t (&marks)[TASK_COUNT], uint32_t tick) {
    for (auto &slot : marks)
        slot = mark(tick);
}

// A supervisor run: checks every CHECK_PERIOD_MS from `start` and lets each task mark on its own period, from its own first
// tick until its own last tick (inclusive; UINT32_MAX for never stopping). Returns the first stall and when it was seen.
struct TaskPlan {
    uint32_t first; // tick of the first mark; UINT32_MAX for a task that never starts
    uint32_t period;
    uint32_t last;
};

struct Stall {
    uint8_t task;
    uint32_t tick;
};

Stall run(uint32_t start, uint32_t end, const TaskPlan (&plan)[TASK_COUNT]) {
    Checker checker(start);
    uint32_t marks[TASK_COUNT] = {};
    uint32_t next[TASK_COUNT];
    for (uint8_t t = 0; t < TASK_COUNT; ++t)
        next[t] = plan[t].first;
    for (uint32_t now = start; now <= end; ++now) {
        for (uint8_t t = 0; t < TASK_COUNT; ++t) {
            if (next[t] == now && now <= plan[t].last) {
                marks[t] = mark(now);
                next[t] = now + plan[t].period;
            }
        }
        if ((now - start) % CHECK_PERIOD_MS == 0) {
            const uint8_t stalled = checker.check(now, marks);
            if (stalled != NONE)
                return {stalled, now};
        }
    }
    return {NONE, 0};
}

constexpr uint32_t NEVER_STOPS = UINT32_MAX;
constexpr uint32_t NOT_STARTED = UINT32_MAX;

// A good boot: setup() creates the tasks between 6 and 8.4 s and returns at 8.5 s; the loop's first pass ends at 8.75 s.
constexpr TaskPlan GOOD_BOOT[TASK_COUNT] = {
    {8750, 250, NEVER_STOPS}, // TASK_LOOP
    {6200, 10, NEVER_STOPS},  // TASK_HEATER
    {6000, 250, NEVER_STOPS}, // TASK_THERMOCOUPLE
    {7000, 2, NEVER_STOPS},   // TASK_ADC
    {8000, 17, NEVER_STOPS},  // TASK_PUMP
    {8550, 100, NEVER_STOPS}, // TASK_BREW_SWITCH: marks once setup() has returned (setupDone())
    {8550, 100, NEVER_STOPS}, // TASK_STEAM_SWITCH
};

} // namespace

void setUp() { /* no shared fixture state */ }
void tearDown() { /* no shared fixture state */ }

// ---- marks ------------------------------------------------------------------------------------------------------

void test_mark_never_reads_as_never() {
    TEST_ASSERT_NOT_EQUAL(NEVER, mark(0));
    TEST_ASSERT_EQUAL_UINT32(1u, mark(0));
    TEST_ASSERT_EQUAL_UINT32(12345u, mark(12345));
    TEST_ASSERT_EQUAL_UINT32(12347u, mark(12346)); // at most one tick late
    TEST_ASSERT_NOT_EQUAL(NEVER, mark(UINT32_MAX));
}

// ---- running --------------------------------------------------------------------------------------------------

void test_fresh_marks_pass() {
    Checker checker(0);
    uint32_t marks[TASK_COUNT];
    markAll(marks, 20000);
    TEST_ASSERT_EQUAL_UINT8(NONE, checker.check(20000, marks));
    TEST_ASSERT_EQUAL_UINT8(NONE, checker.check(20900, marks));
}

void test_each_task_stalls_one_tick_after_its_timeout() {
    for (uint8_t task = 0; task < TASK_COUNT; ++task) {
        Checker checker(0);
        uint32_t marks[TASK_COUNT];
        const uint32_t now = 100000;
        markAll(marks, now);
        marks[task] = mark(now - TIMEOUT_MS[task] - 1); // odd tick, so mark() keeps it as it is
        TEST_ASSERT_EQUAL_UINT8(NONE, checker.check(now - 1, marks));
        TEST_ASSERT_EQUAL_UINT8(task, checker.check(now, marks));
    }
}

void test_first_stalled_task_in_list_order_is_reported() {
    Checker checker(0);
    uint32_t marks[TASK_COUNT];
    markAll(marks, 50001);
    marks[TASK_PUMP] = mark(40001);
    marks[TASK_THERMOCOUPLE] = mark(40001);
    TEST_ASSERT_EQUAL_UINT8(TASK_THERMOCOUPLE, checker.check(50001, marks));
}

// A dead heater task is caught while the loop task keeps running: the loop's own marks must not hide it.
void test_dead_heater_is_caught_while_the_loop_runs() {
    TaskPlan plan[TASK_COUNT];
    for (uint8_t t = 0; t < TASK_COUNT; ++t)
        plan[t] = GOOD_BOOT[t];
    plan[TASK_HEATER].last = 30000;
    const Stall stall = run(0, 60000, plan);
    TEST_ASSERT_EQUAL_UINT8(TASK_HEATER, stall.task);
    TEST_ASSERT_GREATER_THAN_UINT32(30000 + TIMEOUT_MS[TASK_HEATER], stall.tick);
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(30000 + TIMEOUT_MS[TASK_HEATER] + CHECK_PERIOD_MS, stall.tick);
}

void test_each_dead_task_is_caught_within_its_timeout_and_one_check() {
    for (uint8_t task = 0; task < TASK_COUNT; ++task) {
        TaskPlan plan[TASK_COUNT];
        for (uint8_t t = 0; t < TASK_COUNT; ++t)
            plan[t] = GOOD_BOOT[t];
        plan[task].last = 40000;
        const Stall stall = run(0, 60000, plan);
        // The last mark is at or before 40000, on the task's own period.
        const uint32_t lastMark = plan[task].first + (40000 - plan[task].first) / plan[task].period * plan[task].period;
        TEST_ASSERT_EQUAL_UINT8(task, stall.task);
        TEST_ASSERT_GREATER_THAN_UINT32(lastMark + TIMEOUT_MS[task], stall.tick);
        TEST_ASSERT_LESS_OR_EQUAL_UINT32(lastMark + TIMEOUT_MS[task] + CHECK_PERIOD_MS, stall.tick);
    }
}

void test_good_boot_runs_without_a_stall() {
    const Stall stall = run(0, 120000, GOOD_BOOT);
    TEST_ASSERT_EQUAL_UINT8(NONE, stall.task);
}

void test_tasks_at_their_longest_pass_do_not_stall() {
    TaskPlan plan[TASK_COUNT];
    for (uint8_t t = 0; t < TASK_COUNT; ++t)
        plan[t] = {GOOD_BOOT[t].first, LONGEST_PASS_MS[t], NEVER_STOPS};
    const Stall stall = run(0, 120000, plan);
    TEST_ASSERT_EQUAL_UINT8(NONE, stall.task);
}

void test_mark_newer_than_now_is_fresh() {
    Checker checker(0);
    uint32_t marks[TASK_COUNT];
    markAll(marks, 30001);
    marks[TASK_ADC] = mark(30005); // written after the supervisor read the clock
    TEST_ASSERT_EQUAL_UINT8(NONE, checker.check(30001, marks));
}

void test_tick_counter_wrap() {
    const uint32_t start = UINT32_MAX - 20000; // the counter wraps 20 s after the first check
    TaskPlan plan[TASK_COUNT];
    for (uint8_t t = 0; t < TASK_COUNT; ++t)
        plan[t] = {start + GOOD_BOOT[t].first, GOOD_BOOT[t].period, NEVER_STOPS};
    // Runs across the wrap without a stall...
    Checker checker(start);
    uint32_t marks[TASK_COUNT] = {};
    uint32_t next[TASK_COUNT];
    for (uint8_t t = 0; t < TASK_COUNT; ++t)
        next[t] = plan[t].first;
    uint32_t now = start;
    for (uint32_t step = 0; step <= 40000; ++step, ++now) {
        for (uint8_t t = 0; t < TASK_COUNT; ++t) {
            if (next[t] == now) {
                marks[t] = mark(now);
                next[t] = now + plan[t].period;
            }
        }
        if (step % CHECK_PERIOD_MS == 0)
            TEST_ASSERT_EQUAL_UINT8(NONE, checker.check(now, marks));
    }
    // ...and a mark from before the wrap still ages: 2001 ticks across it is a stall, 2000 is not.
    const uint32_t before = UINT32_MAX - 1000; // odd, so mark() keeps it
    markAll(marks, 1001);
    marks[TASK_LOOP] = mark(before);
    TEST_ASSERT_EQUAL_UINT8(NONE, checker.check(before + TIMEOUT_MS[TASK_LOOP], marks));
    TEST_ASSERT_EQUAL_UINT8(TASK_LOOP, checker.check(before + TIMEOUT_MS[TASK_LOOP] + 1, marks));
}

// ---- start-up ----------------------------------------------------------------------------------------------------

void test_no_marks_pass_until_the_startup_budget_ends() {
    Checker checker(500); // the budget counts from the first check
    const uint32_t marks[TASK_COUNT] = {};
    TEST_ASSERT_EQUAL_UINT8(NONE, checker.check(500, marks));
    TEST_ASSERT_EQUAL_UINT8(NONE, checker.check(500 + STARTUP_BUDGET_MS, marks));
    TEST_ASSERT_EQUAL_UINT8(TASK_LOOP, checker.check(500 + STARTUP_BUDGET_MS + 1, marks));
    TEST_ASSERT_FALSE(checker.started());
}

void test_setup_that_never_returns_is_caught() {
    TaskPlan plan[TASK_COUNT];
    for (uint8_t t = 0; t < TASK_COUNT; ++t)
        plan[t] = GOOD_BOOT[t];
    plan[TASK_LOOP].first = NOT_STARTED; // setup() hangs after creating the other tasks, which keep running
    const Stall stall = run(0, 60000, plan);
    TEST_ASSERT_EQUAL_UINT8(TASK_LOOP, stall.task);
    TEST_ASSERT_EQUAL_UINT32(STARTUP_BUDGET_MS + CHECK_PERIOD_MS, stall.tick);
}

void test_task_that_marked_during_startup_is_checked_before_startup_ends() {
    Checker checker(0);
    uint32_t marks[TASK_COUNT] = {};
    marks[TASK_HEATER] = mark(6001);
    TEST_ASSERT_EQUAL_UINT8(NONE, checker.check(6001 + TIMEOUT_MS[TASK_HEATER], marks));
    TEST_ASSERT_EQUAL_UINT8(TASK_HEATER, checker.check(6001 + TIMEOUT_MS[TASK_HEATER] + 1, marks));
    TEST_ASSERT_FALSE(checker.started());
}

void test_startup_ends_at_the_first_loop_mark() {
    Checker checker(0);
    uint32_t marks[TASK_COUNT] = {};
    TEST_ASSERT_EQUAL_UINT8(NONE, checker.check(8700, marks));
    TEST_ASSERT_FALSE(checker.started());
    marks[TASK_LOOP] = mark(8751);
    TEST_ASSERT_EQUAL_UINT8(NONE, checker.check(8800, marks));
    TEST_ASSERT_TRUE(checker.started());
}

void test_task_that_never_starts_is_caught_after_startup() {
    for (uint8_t task = TASK_HEATER; task < TASK_COUNT; ++task) {
        TaskPlan plan[TASK_COUNT];
        for (uint8_t t = 0; t < TASK_COUNT; ++t)
            plan[t] = GOOD_BOOT[t];
        plan[task].first = NOT_STARTED; // e.g. ADSAdc::setup() returning early when the ADC does not answer
        const Stall stall = run(0, 60000, plan);
        // Start-up ends at the first check after the loop's first mark (8800); the task then has its timeout.
        TEST_ASSERT_EQUAL_UINT8(task, stall.task);
        TEST_ASSERT_GREATER_THAN_UINT32(8800 + TIMEOUT_MS[task], stall.tick);
        TEST_ASSERT_LESS_OR_EQUAL_UINT32(8800 + TIMEOUT_MS[task] + CHECK_PERIOD_MS, stall.tick);
    }
}

// The end of start-up is fixed: a loop that keeps marking must not keep extending a missing task's grace.
void test_loop_marks_do_not_extend_a_missing_tasks_grace() {
    Checker checker(0);
    uint32_t marks[TASK_COUNT] = {};
    for (uint32_t now = 9001; now <= 9001 + TIMEOUT_MS[TASK_THERMOCOUPLE]; now += 100) {
        markAll(marks, now);
        marks[TASK_THERMOCOUPLE] = NEVER;
        TEST_ASSERT_EQUAL_UINT8(NONE, checker.check(now, marks));
    }
    const uint32_t now = 9001 + TIMEOUT_MS[TASK_THERMOCOUPLE] + 100;
    markAll(marks, now);
    marks[TASK_THERMOCOUPLE] = NEVER;
    TEST_ASSERT_EQUAL_UINT8(TASK_THERMOCOUPLE, checker.check(now, marks));
}

void test_task_that_starts_late_within_its_timeout_is_not_stalled() {
    TaskPlan plan[TASK_COUNT];
    for (uint8_t t = 0; t < TASK_COUNT; ++t)
        plan[t] = GOOD_BOOT[t];
    plan[TASK_PUMP].first = 8800 + TIMEOUT_MS[TASK_PUMP] - 1; // just inside its grace after the end of start-up
    const Stall stall = run(0, 60000, plan);
    TEST_ASSERT_EQUAL_UINT8(NONE, stall.task);
}

// ---- the configured numbers --------------------------------------------------------------------------------------

void test_timeouts_leave_margin_over_the_longest_pass() {
    for (uint8_t task = 0; task < TASK_COUNT; ++task) {
        TEST_ASSERT_GREATER_OR_EQUAL_UINT32(2 * LONGEST_PASS_MS[task], TIMEOUT_MS[task]);
        TEST_ASSERT_GREATER_OR_EQUAL_UINT32(5 * CHECK_PERIOD_MS, TIMEOUT_MS[task]);
    }
}

void test_heater_and_pump_are_switched_off_within_about_two_seconds() {
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(2000, TIMEOUT_MS[TASK_HEATER]);
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(2000, TIMEOUT_MS[TASK_PUMP]);
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(2000, TIMEOUT_MS[TASK_THERMOCOUPLE]);
}

// T-83: a dead switch task leaves no output on, so its timeout is not held to the two seconds above; it is held to the loop's,
// which a dead rocker is no worse than.
void test_switch_tasks_are_checked_within_the_loops_timeout() {
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(TIMEOUT_MS[TASK_LOOP], TIMEOUT_MS[TASK_BREW_SWITCH]);
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(TIMEOUT_MS[TASK_LOOP], TIMEOUT_MS[TASK_STEAM_SWITCH]);
}

// T-83: the two switch tasks have a slot each, so a dead one is caught while the other runs on.
void test_a_dead_switch_task_is_caught_while_the_other_runs() {
    const uint8_t switches[] = {TASK_BREW_SWITCH, TASK_STEAM_SWITCH};
    for (uint8_t task : switches) {
        TaskPlan plan[TASK_COUNT];
        for (uint8_t t = 0; t < TASK_COUNT; ++t)
            plan[t] = GOOD_BOOT[t];
        plan[task].last = 40000;
        const Stall stall = run(0, 60000, plan);
        TEST_ASSERT_EQUAL_UINT8(task, stall.task);
        const uint32_t lastMark = 8550 + (40000 - 8550) / 100 * 100;
        TEST_ASSERT_GREATER_THAN_UINT32(lastMark + TIMEOUT_MS[task], stall.tick);
        TEST_ASSERT_LESS_OR_EQUAL_UINT32(lastMark + TIMEOUT_MS[task] + CHECK_PERIOD_MS, stall.tick);
    }
}

void test_startup_budget_covers_setup() {
    // About 8 s on a good board (gm_task_watchdog_logic.h); keep at least half of that again in hand.
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(8000 + 8000 / 2, STARTUP_BUDGET_MS);
}

// The checks above hold only lower bounds and three upper ones, so a longer timeout or start-up budget would pass them. These
// are safety limits (faults-and-watchdog.md): pinning the values makes any change to them edit this test on purpose.
void test_the_timeouts_and_the_startup_budget_are_pinned() {
    TEST_ASSERT_EQUAL_UINT8(7, TASK_COUNT); // a new task gets its pinned timeout here
    TEST_ASSERT_EQUAL_UINT32(2000, TIMEOUT_MS[TASK_LOOP]);
    TEST_ASSERT_EQUAL_UINT32(2000, TIMEOUT_MS[TASK_HEATER]);
    TEST_ASSERT_EQUAL_UINT32(1000, TIMEOUT_MS[TASK_THERMOCOUPLE]);
    TEST_ASSERT_EQUAL_UINT32(2000, TIMEOUT_MS[TASK_ADC]);
    TEST_ASSERT_EQUAL_UINT32(1000, TIMEOUT_MS[TASK_PUMP]);
    TEST_ASSERT_EQUAL_UINT32(2000, TIMEOUT_MS[TASK_BREW_SWITCH]);
    TEST_ASSERT_EQUAL_UINT32(2000, TIMEOUT_MS[TASK_STEAM_SWITCH]);
    TEST_ASSERT_EQUAL_UINT32(15000, STARTUP_BUDGET_MS);
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_mark_never_reads_as_never);
    RUN_TEST(test_fresh_marks_pass);
    RUN_TEST(test_each_task_stalls_one_tick_after_its_timeout);
    RUN_TEST(test_first_stalled_task_in_list_order_is_reported);
    RUN_TEST(test_dead_heater_is_caught_while_the_loop_runs);
    RUN_TEST(test_each_dead_task_is_caught_within_its_timeout_and_one_check);
    RUN_TEST(test_good_boot_runs_without_a_stall);
    RUN_TEST(test_tasks_at_their_longest_pass_do_not_stall);
    RUN_TEST(test_mark_newer_than_now_is_fresh);
    RUN_TEST(test_tick_counter_wrap);
    RUN_TEST(test_no_marks_pass_until_the_startup_budget_ends);
    RUN_TEST(test_setup_that_never_returns_is_caught);
    RUN_TEST(test_task_that_marked_during_startup_is_checked_before_startup_ends);
    RUN_TEST(test_startup_ends_at_the_first_loop_mark);
    RUN_TEST(test_task_that_never_starts_is_caught_after_startup);
    RUN_TEST(test_loop_marks_do_not_extend_a_missing_tasks_grace);
    RUN_TEST(test_task_that_starts_late_within_its_timeout_is_not_stalled);
    RUN_TEST(test_timeouts_leave_margin_over_the_longest_pass);
    RUN_TEST(test_heater_and_pump_are_switched_off_within_about_two_seconds);
    RUN_TEST(test_switch_tasks_are_checked_within_the_loops_timeout);
    RUN_TEST(test_a_dead_switch_task_is_caught_while_the_other_runs);
    RUN_TEST(test_startup_budget_covers_setup);
    RUN_TEST(test_the_timeouts_and_the_startup_budget_are_pinned);
    return UNITY_END();
}
