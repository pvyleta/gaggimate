// The wide display's touch rules: a touch that never ends must not freeze the screen, a touch too short to place must not
// press what lies under the last one, and a few missed reads must not end a swipe.

#include "../../../fork/wide/TouchGuard.h"
#include <unity.h>

void setUp() {}
void tearDown() {}

namespace {
constexpr int LAST_X = 469; // the last touch ended here, on Start
constexpr int LAST_Y = 104;

bool read(TouchGuard &guard, bool touched, int x, int y, uint32_t now) {
    return guard.passes(touched, x, y, LAST_X, LAST_Y, now);
}
} // namespace

void test_a_touch_passes_at_its_second_read() {
    TouchGuard guard;
    TEST_ASSERT_FALSE(read(guard, true, 67, 104, 1000));
    TEST_ASSERT_TRUE(read(guard, true, 67, 104, 1010));
}

void test_single_reads_never_add_up_to_a_touch() {
    TouchGuard guard;
    for (uint32_t t = 1000; t < 2000; t += 20) {
        TEST_ASSERT_FALSE(read(guard, true, 67, 104, t));
        TEST_ASSERT_FALSE(read(guard, false, 0, 0, t + 10));
    }
}

void test_a_fast_swipe_passes_at_its_second_read() {
    TouchGuard guard;
    TEST_ASSERT_FALSE(read(guard, true, 300, 104, 1000));
    TEST_ASSERT_TRUE(read(guard, true, 250, 104, 1010));
}

void test_a_one_sample_touch_at_the_last_point_is_dropped() {
    TouchGuard guard;
    TEST_ASSERT_FALSE(read(guard, true, LAST_X, LAST_Y, 1000));
    for (uint32_t t = 1010; t < 1200; t += 10)
        TEST_ASSERT_FALSE(read(guard, false, 0, 0, t));
}

void test_a_dropped_touch_does_not_shorten_the_next_hold() {
    TouchGuard guard;
    TEST_ASSERT_FALSE(read(guard, true, LAST_X, LAST_Y, 1000));
    TEST_ASSERT_FALSE(read(guard, false, 0, 0, 1030));
    TEST_ASSERT_FALSE(read(guard, true, LAST_X, LAST_Y, 1060));
}

void test_a_stale_first_point_gives_way_to_the_finger() {
    TouchGuard guard;
    TEST_ASSERT_FALSE(read(guard, true, LAST_X, LAST_Y, 1000));
    TEST_ASSERT_TRUE(read(guard, true, 67, 104, 1010));
}

void test_a_second_tap_in_the_same_place_passes() {
    TouchGuard guard;
    TEST_ASSERT_FALSE(read(guard, true, LAST_X, LAST_Y, 1000));
    TEST_ASSERT_TRUE(read(guard, true, LAST_X, LAST_Y, 1030));
}

void test_a_still_touch_ends_the_following() {
    FollowLimit limit(200, 100, 1000);
    TEST_ASSERT_FALSE(limit.over(202, 99, 2990)); // a drop of water trembles
    TEST_ASSERT_TRUE(limit.over(200, 100, 3000));
}

void test_a_moving_finger_is_followed_for_longer() {
    FollowLimit limit(200, 100, 1000);
    TEST_ASSERT_FALSE(limit.over(240, 100, 2900));
    TEST_ASSERT_FALSE(limit.over(240, 100, 4800));
    TEST_ASSERT_TRUE(limit.over(240, 100, 4900));
}

void test_swipes_in_a_row_share_one_limit() {
    FollowLimit limit(100, 100, 4000, 1000);
    TEST_ASSERT_FALSE(limit.over(200, 100, 5900));
    TEST_ASSERT_TRUE(limit.over(300, 100, 6000));
}

void test_a_creeping_touch_ends_too() {
    FollowLimit limit(0, 100, 0);
    int x = 0;
    for (uint32_t t = 10; t < FollowLimit::LONGEST_MS; t += 10)
        TEST_ASSERT_FALSE(limit.over(x++, 100, t));
    TEST_ASSERT_TRUE(limit.over(x, 100, FollowLimit::LONGEST_MS));
}

void test_a_stuck_touch_is_ignored_until_it_lifts() {
    TouchGuard guard;
    guard.ignoreUntilLifted(200, 100, 1000);
    for (uint32_t t = 1030; t < 60000; t += 30)
        TEST_ASSERT_FALSE(read(guard, true, 200 + (t / 30) % 3, 100, t));
    TEST_ASSERT_FALSE(read(guard, false, 0, 0, 60010)); // one missed read is no lift
    TEST_ASSERT_FALSE(read(guard, true, 200, 100, 60030));
    TEST_ASSERT_FALSE(read(guard, false, 0, 0, 60060));
    TEST_ASSERT_FALSE(read(guard, false, 0, 0, 60090));
    TEST_ASSERT_FALSE(read(guard, true, 200, 100, 60120));
    TEST_ASSERT_TRUE(read(guard, true, 200, 100, 60150));
}

void test_stop_works_while_a_touch_is_stuck() {
    TouchGuard guard;
    guard.ignoreUntilLifted(200, 100, 1000);
    TEST_ASSERT_FALSE(read(guard, true, 200, 100, 1030));
    TEST_ASSERT_FALSE(read(guard, true, 469, 104, 1060)); // the finger, which the chip reports instead
    TEST_ASSERT_TRUE(read(guard, true, 470, 105, 1090));
}

void test_a_stuck_touch_that_jumps_once_is_no_finger() {
    TouchGuard guard;
    guard.ignoreUntilLifted(200, 100, 1000);
    TEST_ASSERT_FALSE(read(guard, true, 469, 104, 1030));
    TEST_ASSERT_FALSE(read(guard, true, 200, 100, 1060));
    TEST_ASSERT_FALSE(read(guard, true, 300, 100, 1090)); // or that goes on moving
    TEST_ASSERT_FALSE(read(guard, true, 400, 100, 1120));
}

void test_misses_after_a_slow_picture_do_not_end_a_swipe() {
    TouchRelease release;
    release.seen(); // at 1000, then the picture takes 20 ms
    release.missed(1021);
    release.missed(1024);
    TEST_ASSERT_FALSE(release.lifted(1025));
    release.seen();
    release.missed(1050);
    release.missed(1053);
    TEST_ASSERT_FALSE(release.lifted(1053));
}

void test_a_finger_gone_for_10_ms_has_lifted() {
    TouchRelease release;
    TEST_ASSERT_FALSE(release.lifted(5000));
    release.missed(1000);
    TEST_ASSERT_FALSE(release.lifted(1030)); // one miss alone says nothing
    release.missed(1009);
    TEST_ASSERT_FALSE(release.lifted(1009));
    TEST_ASSERT_TRUE(release.lifted(1010));
    release.seen();
    TEST_ASSERT_FALSE(release.lifted(1040));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_touch_passes_at_its_second_read);
    RUN_TEST(test_single_reads_never_add_up_to_a_touch);
    RUN_TEST(test_a_fast_swipe_passes_at_its_second_read);
    RUN_TEST(test_a_one_sample_touch_at_the_last_point_is_dropped);
    RUN_TEST(test_a_dropped_touch_does_not_shorten_the_next_hold);
    RUN_TEST(test_a_stale_first_point_gives_way_to_the_finger);
    RUN_TEST(test_a_second_tap_in_the_same_place_passes);
    RUN_TEST(test_a_still_touch_ends_the_following);
    RUN_TEST(test_a_moving_finger_is_followed_for_longer);
    RUN_TEST(test_swipes_in_a_row_share_one_limit);
    RUN_TEST(test_a_creeping_touch_ends_too);
    RUN_TEST(test_a_stuck_touch_is_ignored_until_it_lifts);
    RUN_TEST(test_stop_works_while_a_touch_is_stuck);
    RUN_TEST(test_a_stuck_touch_that_jumps_once_is_no_finger);
    RUN_TEST(test_misses_after_a_slow_picture_do_not_end_a_swipe);
    RUN_TEST(test_a_finger_gone_for_10_ms_has_lifted);
    return UNITY_END();
}
