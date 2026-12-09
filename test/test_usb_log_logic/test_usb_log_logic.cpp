// Unit tests: the pure parts of the STM32 build's non-blocking USB log (ports/stm32/stm32_compat/src/gm_usb_log_logic.h).
// Host-side, no FreeRTOS or Arduino runtime: pio test -e native -f test_usb_log_logic.

#include <unity.h>

#include <limits.h>
#include <stdio.h>
#include <string.h>

#include "../../ports/stm32/stm32_compat/src/gm_usb_log_logic.h"

using gm_usb_log::judge;
using gm_usb_log::Verdict;

void setUp() {}
void tearDown() {}

// The room check is "all of it or nothing": a write that does not fit is the one that makes USBSerial::write() spin.
void test_no_host_means_nothing_to_do_whatever_the_room() {
    TEST_ASSERT_EQUAL(Verdict::NoHost, judge(false, 127, 10));
    TEST_ASSERT_EQUAL(Verdict::NoHost, judge(false, 0, 10));
    TEST_ASSERT_EQUAL(Verdict::NoHost, judge(false, -1, 10));
}

void test_a_line_that_fits_is_written() {
    TEST_ASSERT_EQUAL(Verdict::Fits, judge(true, 255, 194));
    TEST_ASSERT_EQUAL(Verdict::Fits, judge(true, 127, 1));
}

void test_a_line_that_exactly_fills_the_room_is_written() {
    TEST_ASSERT_EQUAL(Verdict::Fits, judge(true, 127, 127));
    TEST_ASSERT_EQUAL(Verdict::Fits, judge(true, 1, 1));
}

void test_a_line_one_byte_too_long_is_dropped_not_split() {
    TEST_ASSERT_EQUAL(Verdict::NoRoom, judge(true, 127, 128));
    TEST_ASSERT_EQUAL(Verdict::NoRoom, judge(true, 0, 1));
    TEST_ASSERT_EQUAL(Verdict::NoRoom, judge(true, 100, 194));
}

void test_a_line_longer_than_the_free_room_is_dropped_however_long() {
    // Writing 192 bytes into 127 would make USBSerial::write() spin for the rest, so the whole line is dropped.
    TEST_ASSERT_EQUAL(Verdict::NoRoom, judge(true, 127, 194));
    TEST_ASSERT_EQUAL(Verdict::NoRoom, judge(true, 127, 100000));
}

void test_a_negative_free_size_is_no_room_not_a_huge_one() {
    // availableForWrite() returns an int; a naive int/size_t comparison would turn -1 into 4 billion and write.
    TEST_ASSERT_EQUAL(Verdict::NoRoom, judge(true, -1, 1));
    TEST_ASSERT_EQUAL(Verdict::NoRoom, judge(true, INT_MIN, 1));
}

void test_a_length_beyond_int_is_no_room() {
    // A cast of the length to int (as a comparison against an int would do) would make it negative and fit.
    TEST_ASSERT_EQUAL(Verdict::NoRoom, judge(true, INT_MAX, static_cast<size_t>(INT_MAX) + 1u));
    TEST_ASSERT_EQUAL(Verdict::NoRoom, judge(true, 127, static_cast<size_t>(-1)));
}

void test_an_empty_write_fits_when_a_host_is_there() {
    TEST_ASSERT_EQUAL(Verdict::Fits, judge(true, 0, 0));
}

// ---- finishLine --------------------------------------------------------------------------------------------------------

void test_line_gets_cr_lf_after_the_text() {
    char buffer[16];
    snprintf(buffer, sizeof(buffer) - 2, "%s", "abc");
    const size_t length = gm_usb_log::finishLine(buffer, sizeof(buffer), 3);
    TEST_ASSERT_EQUAL_UINT32(5, length);
    TEST_ASSERT_EQUAL_MEMORY("abc\r\n", buffer, 5);
}

void test_an_empty_text_is_just_cr_lf() {
    char buffer[8];
    buffer[0] = 'x';
    const size_t length = gm_usb_log::finishLine(buffer, sizeof(buffer), 0);
    TEST_ASSERT_EQUAL_UINT32(2, length);
    TEST_ASSERT_EQUAL_MEMORY("\r\n", buffer, 2);
}

void test_text_cut_by_snprintf_is_cut_to_what_was_stored() {
    // snprintf into buffer[0..bufferSize-2) returns the untruncated length; the real text is one less than that area.
    char buffer[12];
    memset(buffer, '#', sizeof(buffer));
    const int printed = snprintf(buffer, sizeof(buffer) - 2, "%s", "0123456789ABCDEF"); // stores 9 chars and a NUL
    TEST_ASSERT_EQUAL_INT(16, printed);
    const size_t length = gm_usb_log::finishLine(buffer, sizeof(buffer), printed);
    TEST_ASSERT_EQUAL_UINT32(11, length);
    TEST_ASSERT_EQUAL_MEMORY("012345678\r\n", buffer, 11);
}

void test_the_longest_line_fits_its_buffer() {
    // gm_log: 192 bytes of text area, 194 in all; the frame must never pass the buffer or the 255 bytes of the 4-packet queue.
    char buffer[194];
    memset(buffer, '#', sizeof(buffer));
    char longText[400];
    memset(longText, 'a', sizeof(longText));
    longText[sizeof(longText) - 1] = 0;
    const int printed = snprintf(buffer, 192, "%s", longText);
    const size_t length = gm_usb_log::finishLine(buffer, sizeof(buffer), printed);
    TEST_ASSERT_EQUAL_UINT32(193, length); // 191 characters, CR, LF
    TEST_ASSERT_TRUE(length <= sizeof(buffer));
    TEST_ASSERT_EQUAL_UINT8('\r', static_cast<uint8_t>(buffer[191]));
    TEST_ASSERT_EQUAL_UINT8('\n', static_cast<uint8_t>(buffer[192]));
    TEST_ASSERT_EQUAL(Verdict::Fits, judge(true, 255, length));
    TEST_ASSERT_EQUAL(Verdict::NoRoom, judge(true, 127, length)); // the default 127-byte queue could never take it
}

void test_an_error_from_snprintf_writes_nothing() {
    char buffer[16];
    TEST_ASSERT_EQUAL_UINT32(0, gm_usb_log::finishLine(buffer, sizeof(buffer), -1));
    TEST_ASSERT_EQUAL_UINT32(0, gm_usb_log::finishLine(nullptr, 16, 3));
    TEST_ASSERT_EQUAL_UINT32(0, gm_usb_log::finishLine(buffer, 2, 0)); // no room for even CR LF and a character
}

void test_the_frame_never_passes_the_buffer_for_any_printed_length() {
    for (size_t size = 3; size <= 20; ++size) {
        for (int printed = 0; printed <= 40; ++printed) {
            char area[1 + 20 + 1];
            memset(area, 0x7e, sizeof(area));
            char *buffer = area + 1;
            const size_t length = gm_usb_log::finishLine(buffer, size, printed);
            TEST_ASSERT_TRUE(length >= 2 && length <= size);
            TEST_ASSERT_EQUAL_UINT8(0x7e, static_cast<uint8_t>(area[0]));
            TEST_ASSERT_EQUAL_UINT8(0x7e, static_cast<uint8_t>(area[1 + size]));
        }
    }
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_no_host_means_nothing_to_do_whatever_the_room);
    RUN_TEST(test_a_line_that_fits_is_written);
    RUN_TEST(test_a_line_that_exactly_fills_the_room_is_written);
    RUN_TEST(test_a_line_one_byte_too_long_is_dropped_not_split);
    RUN_TEST(test_a_line_longer_than_the_free_room_is_dropped_however_long);
    RUN_TEST(test_a_negative_free_size_is_no_room_not_a_huge_one);
    RUN_TEST(test_a_length_beyond_int_is_no_room);
    RUN_TEST(test_an_empty_write_fits_when_a_host_is_there);
    RUN_TEST(test_line_gets_cr_lf_after_the_text);
    RUN_TEST(test_an_empty_text_is_just_cr_lf);
    RUN_TEST(test_text_cut_by_snprintf_is_cut_to_what_was_stored);
    RUN_TEST(test_the_longest_line_fits_its_buffer);
    RUN_TEST(test_an_error_from_snprintf_writes_nothing);
    RUN_TEST(test_the_frame_never_passes_the_buffer_for_any_printed_length);
    return UNITY_END();
}
