// The remote screen's parts without LVGL: a test's finger on the panel, the picture's header and a text as JSON.

#include "../../../fork/display/RemoteScreenParts.h"
#include <cstring>
#include <unity.h>

using remote_screen::RemoteTouch;

void setUp() {}
void tearDown() {}

void test_no_finger_until_one_is_put_down() {
    RemoteTouch touch;
    int16_t x = -1;
    int16_t y = -1;
    TEST_ASSERT_FALSE(touch.at(1000, &x, &y));
    TEST_ASSERT_EQUAL(-1, x);
}

void test_a_tap_stays_in_place_and_lifts() {
    RemoteTouch touch;
    int16_t x = 0;
    int16_t y = 0;
    touch.start(67, 104, 67, 104, 0, 1000);
    TEST_ASSERT_TRUE(touch.at(1000, &x, &y));
    TEST_ASSERT_TRUE(touch.at(1000 + RemoteTouch::TAP_MS - 1, &x, &y));
    TEST_ASSERT_EQUAL(67, x);
    TEST_ASSERT_EQUAL(104, y);
    TEST_ASSERT_FALSE(touch.at(1000 + RemoteTouch::TAP_MS, &x, &y));
    TEST_ASSERT_FALSE(touch.at(1000, &x, &y)); // lifted for good, whatever the clock says later
}

void test_a_clock_read_before_the_start_does_not_lift_the_finger() {
    RemoteTouch touch;
    int16_t x = 0;
    int16_t y = 0;
    touch.start(67, 104, 67, 104, 0, 1000);
    TEST_ASSERT_TRUE(touch.at(999, &x, &y)); // read by the driver just before the web task's start()
    TEST_ASSERT_EQUAL(67, x);
    TEST_ASSERT_TRUE(touch.at(1001, &x, &y));
}

void test_a_swipe_moves_in_a_straight_line() {
    RemoteTouch touch;
    int16_t x = 0;
    int16_t y = 0;
    touch.start(268, 40, 268, 220, 200, 5000);
    TEST_ASSERT_TRUE(touch.at(5000, &x, &y));
    TEST_ASSERT_EQUAL(40, y);
    TEST_ASSERT_TRUE(touch.at(5100, &x, &y));
    TEST_ASSERT_EQUAL(268, x);
    TEST_ASSERT_EQUAL(130, y);
    TEST_ASSERT_TRUE(touch.at(5199, &x, &y));
    TEST_ASSERT_INT_WITHIN(1, 219, y);
    TEST_ASSERT_FALSE(touch.at(5200, &x, &y));
}

void test_a_swipe_leftwards_and_over_the_clocks_wrap() {
    RemoteTouch touch;
    int16_t x = 0;
    int16_t y = 0;
    touch.start(480, 100, 60, 100, 0, 0xFFFFFF80u);
    TEST_ASSERT_TRUE(touch.at(0xFFFFFF80u + RemoteTouch::SWIPE_MS / 2, &x, &y));
    TEST_ASSERT_EQUAL(270, x);
    TEST_ASSERT_FALSE(touch.at(0xFFFFFF80u + RemoteTouch::SWIPE_MS, &x, &y));
}

void test_a_touch_never_holds_the_panel_for_long() {
    RemoteTouch touch;
    int16_t x = 0;
    int16_t y = 0;
    touch.start(10, 10, 10, 10, 600000, 0);
    TEST_ASSERT_TRUE(touch.at(RemoteTouch::LONGEST_MS - 1, &x, &y));
    TEST_ASSERT_FALSE(touch.at(RemoteTouch::LONGEST_MS, &x, &y));
}

void test_a_new_touch_replaces_the_one_that_is_down() {
    RemoteTouch touch;
    int16_t x = 0;
    int16_t y = 0;
    touch.start(10, 10, 10, 10, 1000, 0);
    touch.start(300, 50, 300, 50, 0, 100);
    TEST_ASSERT_TRUE(touch.at(120, &x, &y));
    TEST_ASSERT_EQUAL(300, x);
}

void test_the_pictures_header() {
    uint8_t header[remote_screen::BMP_HEADER] = {};
    remote_screen::bmpHeader(header, 536, 240);
    TEST_ASSERT_EQUAL_MEMORY("BM", header, 2);
    uint32_t size = 0;
    int32_t height = 0;
    memcpy(&size, header + 2, 4);
    memcpy(&height, header + 22, 4);
    TEST_ASSERT_EQUAL_UINT32(66 + 536 * 2 * 240, size);
    TEST_ASSERT_EQUAL_UINT32(size, remote_screen::bmpSize(536, 240));
    TEST_ASSERT_EQUAL_INT32(-240, height); // rows from the top
    TEST_ASSERT_EQUAL(16, header[28]);
    TEST_ASSERT_EQUAL(4, remote_screen::bmpStride(1)); // a row is a multiple of four bytes
}

void test_a_text_as_json() {
    std::string out;
    remote_screen::jsonEscape(out, "93 \xC2\xB0"
                                   "C \"a\\b\"\nnext\x01");
    TEST_ASSERT_EQUAL_STRING("93 \xC2\xB0"
                             "C \\\"a\\\\b\\\"\\nnext\\u0001",
                             out.c_str());
    remote_screen::jsonEscape(out, nullptr);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_no_finger_until_one_is_put_down);
    RUN_TEST(test_a_tap_stays_in_place_and_lifts);
    RUN_TEST(test_a_clock_read_before_the_start_does_not_lift_the_finger);
    RUN_TEST(test_a_swipe_moves_in_a_straight_line);
    RUN_TEST(test_a_swipe_leftwards_and_over_the_clocks_wrap);
    RUN_TEST(test_a_touch_never_holds_the_panel_for_long);
    RUN_TEST(test_a_new_touch_replaces_the_one_that_is_down);
    RUN_TEST(test_the_pictures_header);
    RUN_TEST(test_a_text_as_json);
    return UNITY_END();
}
