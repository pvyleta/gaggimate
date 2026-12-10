// Unit tests: the bookkeeping of the STM32 build's esp_timer stand-in (fork/stm32/lib/compat/src/gm_esp_timer_logic.h).
// Host-side, no FreeRTOS or Arduino runtime: pio test -e native -f fork/test_esp_timer_logic.

#include <unity.h>

// By path: the shim's folder is not on the native env's include path, because its freertos/ headers would shadow the stubs.
#include "../../../fork/stm32/lib/compat/src/gm_esp_timer_logic.h"

using gm_esp_timer::NEVER;
using gm_esp_timer::release;
using gm_esp_timer::Table;
using gm_esp_timer::takeDue;

void setUp() {}
void tearDown() {}

static void first(void *) {}
static void second(void *) {}

static int64_t clockNow = 0;
static int clockReads = 0;
static int64_t now() {
    ++clockReads;
    return clockNow;
}

static void arm(esp_timer *timer, int64_t deadline) {
    timer->deadline = deadline;
    timer->armed = true;
}

void test_a_full_table_gives_no_slot() {
    Table<2> table;
    TEST_ASSERT_NOT_NULL(table.claim(first, nullptr));
    TEST_ASSERT_NOT_NULL(table.claim(first, nullptr));
    TEST_ASSERT_NULL(table.claim(first, nullptr));
    TEST_ASSERT_EQUAL_UINT32(2, table.end());
}

void test_a_released_slot_is_claimed_again_disarmed() {
    Table<2> table;
    esp_timer *a = table.claim(first, nullptr);
    table.claim(first, nullptr);
    arm(a, 10);
    release(*a);
    TEST_ASSERT_FALSE(a->used);
    TEST_ASSERT_TRUE(table.earliest() == NEVER);
    int arg = 0;
    esp_timer *c = table.claim(second, &arg);
    TEST_ASSERT_EQUAL_PTR(a, c);
    TEST_ASSERT_TRUE(c->used);
    TEST_ASSERT_FALSE(c->armed);
    TEST_ASSERT_TRUE(c->callback == second);
    TEST_ASSERT_EQUAL_PTR(&arg, c->arg);
    TEST_ASSERT_EQUAL_UINT32(2, table.end());
}

void test_earliest_is_the_first_armed_deadline() {
    Table<3> table;
    TEST_ASSERT_TRUE(table.earliest() == NEVER);
    esp_timer *a = table.claim(first, nullptr);
    esp_timer *b = table.claim(first, nullptr);
    esp_timer *c = table.claim(first, nullptr);
    arm(a, 300);
    arm(b, 100);
    c->deadline = 5; // not armed
    TEST_ASSERT_TRUE(table.earliest() == 100);
}

void test_a_due_timer_is_taken_once() {
    Table<1> table;
    int arg = 0;
    esp_timer *a = table.claim(first, &arg);
    arm(a, 100);
    void (*callback)(void *) = nullptr;
    void *got = nullptr;
    clockNow = 99;
    TEST_ASSERT_FALSE(takeDue(*a, now, callback, got));
    TEST_ASSERT_TRUE(a->armed);
    clockNow = 100;
    TEST_ASSERT_TRUE(takeDue(*a, now, callback, got));
    TEST_ASSERT_TRUE(callback == first);
    TEST_ASSERT_EQUAL_PTR(&arg, got);
    TEST_ASSERT_FALSE(takeDue(*a, now, callback, got));
}

void test_the_clock_is_not_read_for_a_disarmed_timer() {
    Table<1> table;
    esp_timer *a = table.claim(first, nullptr);
    void (*callback)(void *) = nullptr;
    void *got = nullptr;
    clockReads = 0;
    TEST_ASSERT_FALSE(takeDue(*a, now, callback, got));
    TEST_ASSERT_EQUAL_INT(0, clockReads);
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_a_full_table_gives_no_slot);
    RUN_TEST(test_a_released_slot_is_claimed_again_disarmed);
    RUN_TEST(test_earliest_is_the_first_armed_deadline);
    RUN_TEST(test_a_due_timer_is_taken_once);
    RUN_TEST(test_the_clock_is_not_read_for_a_disarmed_timer);
    return UNITY_END();
}
