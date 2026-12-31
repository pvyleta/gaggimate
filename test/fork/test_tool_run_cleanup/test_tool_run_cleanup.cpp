// Pins when the module puts the machine back after a pump tool whose page is gone (fork/display/ToolRunCleanup.h).
#include <unity.h>

#include <ToolRunCleanup.h>

using tool_run::Cleanup;

void setUp() {}
void tearDown() {}

namespace {

constexpr uint32_t WAIT = Cleanup::WAIT_MS;

void test_a_tools_profile_left_selected_is_due_after_the_wait() {
    Cleanup c;
    c.selected("espresso", 0);
    c.selected("tube-fill", 1000);
    TEST_ASSERT_FALSE(c.due(true, 1000 + WAIT - 1));
    TEST_ASSERT_TRUE(c.due(true, 1000 + WAIT));
    TEST_ASSERT_EQUAL_STRING("tube-fill", c.toolProfile().c_str());
    TEST_ASSERT_EQUAL_STRING("espresso", c.previous().c_str());
}

void test_every_tools_profile_says_what_it_does() {
    using tool_run::Tool;
    TEST_ASSERT_TRUE(tool_run::toolOf("pump-flow-calibration") == Tool::Calibration);
    TEST_ASSERT_TRUE(tool_run::toolOf("pump-flow-calibration-setup") == Tool::Calibration);
    TEST_ASSERT_TRUE(tool_run::toolOf("pump-flow-calibration-run") == Tool::Calibration);
    TEST_ASSERT_TRUE(tool_run::toolOf("tube-fill") == Tool::TubeFill);
    TEST_ASSERT_TRUE(tool_run::toolOf("espresso") == Tool::None);
}

void test_the_old_cooling_profile_is_still_put_back_but_no_tool() {
    Cleanup c;
    c.selected("boiler-cooling", 0); // as found at the start after an update
    TEST_ASSERT_TRUE(c.due(true, WAIT));
    TEST_ASSERT_TRUE(tool_run::toolOf("boiler-cooling") == tool_run::Tool::None);
}

void test_the_wait_starts_when_the_run_ends() {
    Cleanup c;
    c.selected("tube-fill", 0);
    TEST_ASSERT_FALSE(c.due(false, 90000));
    TEST_ASSERT_FALSE(c.due(true, 90000 + WAIT - 1));
    TEST_ASSERT_TRUE(c.due(true, 90000 + WAIT));
}

void test_the_page_that_puts_it_back_in_time_leaves_nothing_to_do() {
    Cleanup c;
    c.selected("tube-fill", 0);
    TEST_ASSERT_FALSE(c.due(true, WAIT - 1));
    c.selected("espresso", WAIT - 1);
    TEST_ASSERT_FALSE(c.due(true, 10 * WAIT));
}

void test_the_next_run_of_a_tool_starts_the_wait_again() {
    Cleanup c;
    c.selected("espresso", 0);
    c.selected("pump-flow-calibration-run", 0);
    c.selected("pump-flow-calibration-run", WAIT - 1);
    TEST_ASSERT_FALSE(c.due(true, WAIT + 1000));
    TEST_ASSERT_EQUAL_STRING("espresso", c.previous().c_str());
}

void test_a_failed_clean_up_is_tried_again() {
    Cleanup c;
    c.selected("tube-fill", 0);
    TEST_ASSERT_TRUE(c.due(true, WAIT));
    TEST_ASSERT_FALSE(c.due(true, WAIT + 1));
    TEST_ASSERT_TRUE(c.due(true, 2 * WAIT));
    TEST_ASSERT_EQUAL_STRING("", c.previous().c_str());
}

void test_the_clock_may_roll_over() {
    Cleanup c;
    const uint32_t start = UINT32_MAX - 1000;
    c.selected("tube-fill", start);
    TEST_ASSERT_FALSE(c.due(true, start + WAIT - 1));
    TEST_ASSERT_TRUE(c.due(true, start + WAIT));
}

} // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_tools_profile_left_selected_is_due_after_the_wait);
    RUN_TEST(test_every_tools_profile_says_what_it_does);
    RUN_TEST(test_the_old_cooling_profile_is_still_put_back_but_no_tool);
    RUN_TEST(test_the_wait_starts_when_the_run_ends);
    RUN_TEST(test_the_page_that_puts_it_back_in_time_leaves_nothing_to_do);
    RUN_TEST(test_the_next_run_of_a_tool_starts_the_wait_again);
    RUN_TEST(test_a_failed_clean_up_is_tried_again);
    RUN_TEST(test_the_clock_may_roll_over);
    return UNITY_END();
}
