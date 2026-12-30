// Unit tests: the pure parts of the STM32 bring-up diagnostics (fork/stm32/lib/runtime/src/gm_diag_logic.h).
// Host-side, no FreeRTOS or Arduino runtime: pio test -e native -f fork/test_diag_logic.

#include <unity.h>

#include <string.h>

#include <gm_diag_logic.h>

using namespace gm_diag_logic;

void setUp() {}
void tearDown() {}

void test_line_builds_key_value_text() {
    char buffer[64];
    Line line(buffer, sizeof(buffer));
    line.str("[12][I][diag] adc").field("conv", 498).field("stk", 2500, 3072);
    TEST_ASSERT_EQUAL_STRING("[12][I][diag] adc conv=498 stk=2500/3072", line.c_str());
    TEST_ASSERT_EQUAL_UINT32(strlen(line.c_str()), line.size());
    TEST_ASSERT_FALSE(line.truncated());
}

void test_integers_at_the_edges() {
    char buffer[64];
    Line line(buffer, sizeof(buffer));
    line.u32(0).chr(' ').u32(9).chr(' ').u32(10).chr(' ').u32(4294967295u);
    TEST_ASSERT_EQUAL_STRING("0 9 10 4294967295", line.c_str());
}

void test_line_never_writes_past_its_buffer() {
    // Guard bytes on both sides of a small buffer, filled with a pattern: nothing may change them.
    char area[3 + 16 + 3];
    memset(area, 0x7e, sizeof(area));
    char *buffer = area + 3;
    Line line(buffer, 16);
    line.str("0123456789").field("a", 123456789).str("tail");
    TEST_ASSERT_TRUE(line.truncated());
    TEST_ASSERT_EQUAL_UINT32(15, line.size()); // room for 15 characters and the NUL
    TEST_ASSERT_EQUAL_UINT8(0, static_cast<uint8_t>(buffer[15]));
    TEST_ASSERT_EQUAL_STRING_LEN("0123456789 a=12", buffer, 15);
    for (int i = 0; i < 3; ++i) {
        TEST_ASSERT_EQUAL_UINT8(0x7e, static_cast<uint8_t>(area[i]));
        TEST_ASSERT_EQUAL_UINT8(0x7e, static_cast<uint8_t>(area[3 + 16 + i]));
    }
}

void test_line_of_zero_and_one_byte_buffers() {
    char guard[4] = {0x7e, 0x7e, 0x7e, 0x7e};
    Line none(guard, 0); // no room, not even for the NUL: nothing may be written
    none.str("abc").u32(7);
    TEST_ASSERT_TRUE(none.truncated());
    TEST_ASSERT_EQUAL_UINT8(0x7e, static_cast<uint8_t>(guard[0]));
    Line one(guard, 1); // room for the NUL only
    one.str("abc");
    TEST_ASSERT_TRUE(one.truncated());
    TEST_ASSERT_EQUAL_UINT32(0, one.size());
    TEST_ASSERT_EQUAL_UINT8(0, static_cast<uint8_t>(guard[0]));
    TEST_ASSERT_EQUAL_UINT8(0x7e, static_cast<uint8_t>(guard[1]));
}

void test_clear_starts_over() {
    char buffer[16];
    Line line(buffer, sizeof(buffer));
    line.str("a very long line that does not fit");
    TEST_ASSERT_TRUE(line.truncated());
    line.clear();
    TEST_ASSERT_FALSE(line.truncated());
    TEST_ASSERT_EQUAL_UINT32(0, line.size());
    line.str("ok");
    TEST_ASSERT_EQUAL_STRING("ok", line.c_str());
}

void test_task_labels() {
    char label[MAX_LABEL + 1];
    taskLabel("Heater::loop", label);
    TEST_ASSERT_EQUAL_STRING("Heater", label);
    taskLabel("Max31855Thermocouple::monitor", label);
    TEST_ASSERT_EQUAL_STRING("Max31855Th", label); // cut at MAX_LABEL characters
    taskLabel("loop", label);
    TEST_ASSERT_EQUAL_STRING("loop", label);
    taskLabel("esp_timer", label);
    TEST_ASSERT_EQUAL_STRING("esp_timer", label);
    taskLabel("Tmr Svc", label);
    TEST_ASSERT_EQUAL_STRING("Tmr_Svc", label); // a space would split the key=value pair
    taskLabel("", label);
    TEST_ASSERT_EQUAL_STRING("", label);
    taskLabel("a:b", label);
    TEST_ASSERT_EQUAL_STRING("a:b", label); // a single colon is not the separator
    taskLabel(nullptr, label);
    TEST_ASSERT_EQUAL_STRING("", label);
}

void test_task_label_stays_inside_its_buffer() {
    char area[2 + MAX_LABEL + 1 + 2];
    memset(area, 0x7e, sizeof(area));
    char (&label)[MAX_LABEL + 1] = *reinterpret_cast<char (*)[MAX_LABEL + 1]>(area + 2);
    taskLabel("GaggiMateServer", label);
    TEST_ASSERT_EQUAL_STRING("GaggiMateS", label);
    TEST_ASSERT_EQUAL_UINT8(0x7e, static_cast<uint8_t>(area[1]));
    TEST_ASSERT_EQUAL_UINT8(0x7e, static_cast<uint8_t>(area[2 + MAX_LABEL + 1]));
}

void test_untouched_stack_is_counted_from_the_low_end() {
    uint32_t stack[256];
    for (auto &word : stack)
        word = MSP_PATTERN;
    TEST_ASSERT_EQUAL_UINT32(1024, untouchedBytes(stack, 256, MSP_PATTERN)); // never used
    for (int i = 192; i < 256; ++i)                                          // the top 256 bytes have been used
        stack[i] = 0x12345678u;
    TEST_ASSERT_EQUAL_UINT32(768, untouchedBytes(stack, 256, MSP_PATTERN));
    stack[0] = 0; // the very bottom reached: nothing left
    TEST_ASSERT_EQUAL_UINT32(0, untouchedBytes(stack, 256, MSP_PATTERN));
}

void test_untouched_stack_ignores_a_gap_above_the_first_hit() {
    // The deepest use is what counts: pattern words that survive above a modified word are not margin.
    uint32_t stack[8] = {MSP_PATTERN, MSP_PATTERN, 1, MSP_PATTERN, MSP_PATTERN, MSP_PATTERN, MSP_PATTERN, MSP_PATTERN};
    TEST_ASSERT_EQUAL_UINT32(8, untouchedBytes(stack, 8, MSP_PATTERN));
}

void test_per_second_rounds_to_the_nearest() {
    TEST_ASSERT_EQUAL_UINT32(500, perSecond(5000, 10000));
    TEST_ASSERT_EQUAL_UINT32(498, perSecond(4980, 10000));
    TEST_ASSERT_EQUAL_UINT32(1, perSecond(1, 1000));
    TEST_ASSERT_EQUAL_UINT32(1, perSecond(5, 10000));                    // 0.5 per second rounds up
    TEST_ASSERT_EQUAL_UINT32(0, perSecond(4, 10000));                    // 0.4 rounds down
    TEST_ASSERT_EQUAL_UINT32(0, perSecond(100, 0));                      // no time elapsed
    TEST_ASSERT_EQUAL_UINT32(4294967u, perSecond(4294967295u, 1000000)); // no overflow of the intermediate product
}

void test_mark_age() {
    using task_watchdog::mark;
    TEST_ASSERT_EQUAL_UINT32(0, markAge(5000, task_watchdog::NEVER)); // never marked
    TEST_ASSERT_EQUAL_UINT32(249, markAge(5000, mark(4750)));         // marks are `tick | 1`, so up to one tick short
    TEST_ASSERT_EQUAL_UINT32(0, markAge(5000, mark(5000)));           // 5001: newer than the clock read after it
    TEST_ASSERT_EQUAL_UINT32(0, markAge(5000, mark(5100)));
    TEST_ASSERT_EQUAL_UINT32(21, markAge(20, mark(0xFFFFFFFEu))); // across the tick counter's wrap
}

// A task that marks every `period` ticks, sampled every `step` ticks for `ticks`, from tick 1000 on.
static void sampleRun(MarkAges &ages, uint8_t task, uint32_t period, uint32_t step, uint32_t ticks) {
    uint32_t marks[task_watchdog::TASK_COUNT] = {};
    for (uint32_t now = 1000; now < 1000 + ticks; ++now) {
        if (now % period == 0)
            marks[task] = task_watchdog::mark(now);
        if (now % step == 0)
            ages.sample(now, marks);
    }
}

void test_mark_ages_come_within_a_sample_period_of_the_gap() {
    MarkAges ages;
    sampleRun(ages, task_watchdog::TASK_LOOP, 250, 10, 10000); // samples land just before each mark
    TEST_ASSERT_EQUAL_UINT32(239, ages.take(task_watchdog::TASK_LOOP));
    sampleRun(ages, task_watchdog::TASK_LOOP, 255, 10, 10000); // and anywhere in the last sample period
    const uint32_t loop = ages.take(task_watchdog::TASK_LOOP);
    TEST_ASSERT_TRUE(loop > 255 - 10 && loop < 255);
    sampleRun(ages, task_watchdog::TASK_PUMP, 17, 10, 10000); // a gap shorter than a sample period
    const uint32_t pump = ages.take(task_watchdog::TASK_PUMP);
    TEST_ASSERT_TRUE(pump > 10 && pump < 17);
    TEST_ASSERT_EQUAL_UINT32(0, ages.take(task_watchdog::TASK_HEATER)); // never marked
}

void test_mark_ages_take_starts_over() {
    MarkAges ages;
    uint32_t marks[task_watchdog::TASK_COUNT] = {};
    marks[task_watchdog::TASK_ADC] = task_watchdog::mark(100);
    ages.sample(900, marks);
    ages.sample(400, marks); // a younger age does not replace the oldest
    TEST_ASSERT_EQUAL_UINT32(799, ages.take(task_watchdog::TASK_ADC));
    TEST_ASSERT_EQUAL_UINT32(0, ages.take(task_watchdog::TASK_ADC));
    ages.sample(300, marks);
    TEST_ASSERT_EQUAL_UINT32(199, ages.take(task_watchdog::TASK_ADC));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_line_builds_key_value_text);
    RUN_TEST(test_integers_at_the_edges);
    RUN_TEST(test_line_never_writes_past_its_buffer);
    RUN_TEST(test_line_of_zero_and_one_byte_buffers);
    RUN_TEST(test_clear_starts_over);
    RUN_TEST(test_task_labels);
    RUN_TEST(test_task_label_stays_inside_its_buffer);
    RUN_TEST(test_untouched_stack_is_counted_from_the_low_end);
    RUN_TEST(test_untouched_stack_ignores_a_gap_above_the_first_hit);
    RUN_TEST(test_per_second_rounds_to_the_nearest);
    RUN_TEST(test_mark_age);
    RUN_TEST(test_mark_ages_come_within_a_sample_period_of_the_gap);
    RUN_TEST(test_mark_ages_take_starts_over);
    return UNITY_END();
}
