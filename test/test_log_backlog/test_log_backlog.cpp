// Unit tests: the STM32 build's log backlog for bursts of lines (ports/stm32/stm32_compat/src/gm_log_backlog_logic.h), and the
// pacing it gives the serial `S` dump together with the non-blocking write rule (gm_usb_log_logic.h).
// Host-side, no FreeRTOS or Arduino runtime: pio test -e native -f test_log_backlog.

#include <unity.h>

#include <stdio.h>
#include <string.h>
#include <string>

#include "../../ports/stm32/stm32_compat/src/gm_log_backlog_logic.h"
#include "../../ports/stm32/stm32_compat/src/gm_usb_log_logic.h"

using gm_usb_log::Backlog;
using gm_usb_log::judge;
using gm_usb_log::Verdict;

void setUp() {}
void tearDown() {}

static bool append(Backlog<64> &b, const char *text) { return b.append(text, strlen(text)); }

static std::string take(Backlog<64> &b) {
    const char *line = nullptr;
    const size_t length = b.front(line);
    std::string out(line == nullptr ? "" : line, length);
    b.pop(length);
    return out;
}

void test_an_empty_backlog_has_no_line() {
    Backlog<64> b;
    const char *line = nullptr;
    TEST_ASSERT_TRUE(b.empty());
    TEST_ASSERT_EQUAL_UINT32(0, b.front(line));
    b.pop(5); // harmless
    TEST_ASSERT_TRUE(b.empty());
}

void test_lines_come_out_whole_and_in_order() {
    Backlog<64> b;
    TEST_ASSERT_TRUE(append(b, "one\r\n"));
    TEST_ASSERT_TRUE(append(b, "two two\r\n"));
    TEST_ASSERT_TRUE(append(b, "\r\n"));
    TEST_ASSERT_EQUAL_UINT32(16, b.size());
    TEST_ASSERT_EQUAL_STRING("one\r\n", take(b).c_str());
    TEST_ASSERT_EQUAL_STRING("two two\r\n", take(b).c_str());
    TEST_ASSERT_EQUAL_STRING("\r\n", take(b).c_str());
    TEST_ASSERT_TRUE(b.empty());
}

void test_a_line_that_does_not_fit_is_refused_and_nothing_changes() {
    Backlog<16> b;
    TEST_ASSERT_TRUE(b.append("0123456789\r\n", 12));
    TEST_ASSERT_FALSE(b.append("abcde\r\n", 7)); // 12 + 7 > 16
    TEST_ASSERT_FALSE(b.append("abcd\n", 5));    // one byte more than the 4 left
    TEST_ASSERT_EQUAL_UINT32(12, b.size());
    TEST_ASSERT_TRUE(b.append("abc\n", 4)); // exactly fills it
    TEST_ASSERT_EQUAL_UINT32(16, b.size());
    TEST_ASSERT_FALSE(b.append("x\n", 2));
    TEST_ASSERT_FALSE(b.append("", 0));
    Backlog<16> c;
    TEST_ASSERT_FALSE(c.append("0123456789abcdefg", 17)); // longer than the whole buffer
    TEST_ASSERT_TRUE(c.empty());
}

void test_room_freed_at_the_front_is_reused() {
    Backlog<16> b;
    TEST_ASSERT_TRUE(b.append("aaaaa\n", 6));
    TEST_ASSERT_TRUE(b.append("bbbbb\n", 6));
    const char *line = nullptr;
    b.pop(b.front(line));                        // "aaaaa\n" sent
    TEST_ASSERT_TRUE(b.append("cccccccc\n", 9)); // fits only once "bbbbb\n" moves to the start
    std::string rest;
    while (!b.empty()) {
        const size_t length = b.front(line);
        rest.append(line, length);
        b.pop(length);
    }
    TEST_ASSERT_EQUAL_STRING("bbbbb\ncccccccc\n", rest.c_str());
}

void test_text_without_a_newline_comes_out_as_one_piece() {
    Backlog<64> b;
    TEST_ASSERT_TRUE(append(b, "a\nbc"));
    TEST_ASSERT_EQUAL_STRING("a\n", take(b).c_str());
    TEST_ASSERT_EQUAL_STRING("bc", take(b).c_str());
    TEST_ASSERT_TRUE(b.empty());
}

void test_clear_empties_it() {
    Backlog<64> b;
    append(b, "x\r\n");
    b.clear();
    TEST_ASSERT_TRUE(b.empty());
    TEST_ASSERT_TRUE(append(b, "y\r\n"));
    TEST_ASSERT_EQUAL_STRING("y\r\n", take(b).c_str());
}

// The case the backlog exists for (T-18): the 26-line `S` dump of the V3 config, each line as gm_log frames it (at most
// 192 + 2 bytes), parked in the 2,048-byte backlog in one pass and sent a line at a time on later passes. A pass may queue only
// whole lines that fit the room left in the 255-byte transmit queue; the host empties the queue between passes (a loop pass is
// 250 ms, the host drains 64 bytes per millisecond). Everything arrives, in order, and no pass waits.
void test_the_status_dump_arrives_whole_over_a_few_passes() {
    static Backlog<2048> b;
    std::string sent, expected;
    char line[200];
    for (int i = 0; i < 26; ++i) {
        const int n =
            snprintf(line, sizeof(line), "[12345678][I][Controller] \xe2\x95\x91  \xe2\x94\x9c\xe2\x94\x80 Line %02d: %s\r\n", i,
                     "-1234.56 / 123456 (100.00%)");
        TEST_ASSERT_TRUE(b.append(line, static_cast<size_t>(n)));
        expected.append(line, static_cast<size_t>(n));
    }
    TEST_ASSERT_LESS_OR_EQUAL(2048, expected.size());
    int passes = 0;
    while (!b.empty() && passes < 100) {
        ++passes;
        int room = 255; // the host has drained the queue since the last pass
        const char *front = nullptr;
        size_t length;
        while ((length = b.front(front)) != 0) {
            if (judge(true, room, length) != Verdict::Fits)
                break; // the rest at the next pass
            sent.append(front, length);
            room -= static_cast<int>(length);
            b.pop(length);
        }
    }
    TEST_ASSERT_TRUE(b.empty());
    TEST_ASSERT_EQUAL_STRING(expected.c_str(), sent.c_str());
    TEST_ASSERT_LESS_OR_EQUAL(12, passes); // about 3 s at one pass per 250 ms
}

// A host that stops reading: each pass finds no room, nothing is lost from the backlog, and nothing waits.
void test_a_host_that_does_not_read_keeps_the_lines_waiting() {
    Backlog<64> b;
    append(b, "first\r\n");
    append(b, "second\r\n");
    const char *front = nullptr;
    for (int pass = 0; pass < 5; ++pass) {
        const size_t length = b.front(front);
        TEST_ASSERT_EQUAL(Verdict::NoRoom, judge(true, 0, length));
    }
    TEST_ASSERT_EQUAL_STRING("first\r\n", take(b).c_str());
    TEST_ASSERT_EQUAL_STRING("second\r\n", take(b).c_str());
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_an_empty_backlog_has_no_line);
    RUN_TEST(test_lines_come_out_whole_and_in_order);
    RUN_TEST(test_a_line_that_does_not_fit_is_refused_and_nothing_changes);
    RUN_TEST(test_room_freed_at_the_front_is_reused);
    RUN_TEST(test_text_without_a_newline_comes_out_as_one_piece);
    RUN_TEST(test_clear_empties_it);
    RUN_TEST(test_the_status_dump_arrives_whole_over_a_few_passes);
    RUN_TEST(test_a_host_that_does_not_read_keeps_the_lines_waiting);
    return UNITY_END();
}
