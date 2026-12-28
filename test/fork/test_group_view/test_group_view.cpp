// Pins the status bar's words about the group head (fork/display/GroupView.h): one countdown that names the group
// once the warm-up estimates it, Warming up or Group warming before that, and nothing once the group is warm.
#include <unity.h>

#include <GroupView.h>

#include <cstring>

using group_view::GroupView;

void setUp() {}
void tearDown() {}

namespace {

const char *text(const GroupView &v, bool canBrew = false) {
    static char buf[32];
    return group_view::statusText(v, canBrew, buf, sizeof(buf));
}

void test_the_boost_has_no_time_yet() {
    GroupView v;
    v.held = v.boosting = true;
    v.boostSecondsLeft = 92; // the boost's own clock: not the time to ready
    v.warmSecondsLeft = 400;
    TEST_ASSERT_EQUAL_STRING("Warming up", text(v));
    TEST_ASSERT_EQUAL_UINT32(0, group_view::readyMinutes(v));
}

void test_the_coast_and_the_warming_count_down_to_a_warm_group() {
    GroupView v;
    v.held = true;
    TEST_ASSERT_EQUAL_STRING("Warming up", text(v)); // no estimate yet
    v.warmSecondsLeft = 6 * 60 - 20;
    TEST_ASSERT_EQUAL_STRING("Group warm in 6 min", text(v)); // rounded up
    v.held = false;
    v.group = GroupView::Group::Warming;
    v.warmSecondsLeft = 1;
    TEST_ASSERT_EQUAL_STRING("Group warm in 1 min", text(v));
    v.warmSecondsLeft = 999 * 60; // the longest still fits the buffer
    TEST_ASSERT_EQUAL_STRING("Group warm in 999 min", text(v));
}

void test_without_an_estimate_the_words_say_what_still_warms() {
    GroupView v;
    v.group = GroupView::Group::Warming;
    TEST_ASSERT_EQUAL_STRING("Warming up", text(v, false));
    TEST_ASSERT_EQUAL_STRING("Group warming", text(v, true));
}

void test_a_warm_or_unknown_group_says_nothing() {
    GroupView v;
    TEST_ASSERT_NULL(text(v));
    v.group = GroupView::Group::Warm;
    v.warmSecondsLeft = 30;
    TEST_ASSERT_NULL(text(v));
}

struct StatusWithEstimate {
    float groupTempC;
};
struct StatusWithout {
    int group;
};

void test_the_estimate_is_read_only_where_the_status_has_it() {
    TEST_ASSERT_EQUAL_FLOAT(86.5f, group_view::groupTempOf(StatusWithEstimate{86.5f}, 0));
    TEST_ASSERT_EQUAL_FLOAT(-1.0f, group_view::groupTempOf(StatusWithout{1}, 0));
}

} // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_the_boost_has_no_time_yet);
    RUN_TEST(test_the_coast_and_the_warming_count_down_to_a_warm_group);
    RUN_TEST(test_without_an_estimate_the_words_say_what_still_warms);
    RUN_TEST(test_a_warm_or_unknown_group_says_nothing);
    RUN_TEST(test_the_estimate_is_read_only_where_the_status_has_it);
    return UNITY_END();
}
