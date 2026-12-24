// Pins the status bar's words about the group head (fork/display/GroupView.h): the boost and the warming with their
// time left when there is one, and nothing once the group is warm.
#include <unity.h>

#include <GroupView.h>

#include <cstring>

using group_view::GroupView;

void setUp() {}
void tearDown() {}

namespace {

const char *text(const GroupView &v) {
    static char buf[24];
    return group_view::statusText(v, buf, sizeof(buf));
}

void test_the_boost_shows_its_time_left() {
    GroupView v;
    v.held = v.boosting = true;
    v.boostSecondsLeft = 92;
    TEST_ASSERT_EQUAL_STRING("Boost 1:32", text(v));
    v.boostSecondsLeft = 0;
    TEST_ASSERT_EQUAL_STRING("Boost", text(v));
}

void test_the_coast_says_cooling() {
    GroupView v;
    v.held = true;
    TEST_ASSERT_EQUAL_STRING("Cooling", text(v));
}

void test_warming_shows_the_estimate_when_there_is_one() {
    GroupView v;
    v.group = GroupView::Group::Warming;
    TEST_ASSERT_EQUAL_STRING("Group warming", text(v));
    v.warmSecondsLeft = 4 * 60 + 5;
    TEST_ASSERT_EQUAL_STRING("Group warming 4:05", text(v));
    v.warmSecondsLeft = 99 * 60 + 59; // the longest still fits the buffer
    TEST_ASSERT_EQUAL_STRING("Group warming 99:59", text(v));
}

void test_a_warm_or_unknown_group_says_nothing() {
    GroupView v;
    TEST_ASSERT_NULL(text(v));
    v.group = GroupView::Group::Warm;
    v.warmSecondsLeft = 30;
    TEST_ASSERT_NULL(text(v));
}

} // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_the_boost_shows_its_time_left);
    RUN_TEST(test_the_coast_says_cooling);
    RUN_TEST(test_warming_shows_the_estimate_when_there_is_one);
    RUN_TEST(test_a_warm_or_unknown_group_says_nothing);
    return UNITY_END();
}
