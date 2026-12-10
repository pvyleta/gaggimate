// Unit tests: the controller log over J1 (SQ-03; remote-log.md 5). The controller's line ring
// (fork/stm32/lib/runtime/src/gm_remote_log_logic.h), the channel's wire format and the module's frame tracker
// (fork/lib/gm_j1/src/UartLog.h), and the module's text ring (fork/display/LogTextRing.h).
// Host-side, no FreeRTOS or Arduino runtime: pio test -e native -f fork/test_remote_log.

#include <unity.h>

#include <stdint.h>
#include <string.h>
#include <string>

#include "../../../fork/display/LogTextRing.h"
#include "../../../fork/lib/gm_j1/src/UartLog.h"
#include <gm_remote_log_logic.h>

using gm_remote_log::LineRing;
namespace wire = gm_uart_log;

void setUp() {}
void tearDown() {}

template <size_t N> static void push(LineRing<N> &ring, const char *text) { ring.push(text, strlen(text)); }

template <size_t N> static std::string take(LineRing<N> &ring, size_t cap) {
    char out[256];
    const size_t length = ring.take(out, cap);
    return std::string(out, length);
}

// ---- Controller: LineRing ----------------------------------------------------------------------------------------------

static void test_ring_gives_lines_back_in_order() {
    LineRing<64> ring;
    push(ring, "one\n");
    push(ring, "two\n");
    TEST_ASSERT_EQUAL_size_t(8, ring.size());
    TEST_ASSERT_EQUAL_STRING("one\ntwo\n", take(ring, 64).c_str());
    TEST_ASSERT_TRUE(ring.empty());
    TEST_ASSERT_EQUAL_UINT32(0, ring.lost());
}

static void test_ring_take_stops_at_a_line_boundary() {
    LineRing<64> ring;
    push(ring, "aaaa\n");
    push(ring, "bbbb\n");
    push(ring, "cc\n");
    TEST_ASSERT_EQUAL_STRING("aaaa\n", take(ring, 9).c_str()); // "bbbb\n" would not fit in the 4 bytes left
    TEST_ASSERT_EQUAL_STRING("bbbb\ncc\n", take(ring, 9).c_str());
    TEST_ASSERT_EQUAL_STRING("", take(ring, 9).c_str());
}

static void test_ring_full_drops_oldest_whole_lines() {
    LineRing<16> ring;
    push(ring, "11111\n"); // 6
    push(ring, "22222\n"); // 12
    push(ring, "333\n");   // 16: exactly full
    TEST_ASSERT_EQUAL_size_t(16, ring.size());
    TEST_ASSERT_EQUAL_UINT32(0, ring.lost());
    push(ring, "44444\n"); // needs 6: the first line goes
    TEST_ASSERT_EQUAL_UINT32(1, ring.lost());
    TEST_ASSERT_EQUAL_STRING("22222\n333\n44444\n", take(ring, 64).c_str());
}

static void test_ring_drops_as_many_lines_as_needed() {
    LineRing<16> ring;
    push(ring, "a\n");
    push(ring, "b\n");
    push(ring, "c\n");
    push(ring, "0123456789abcd\n"); // 15 bytes: all three older lines must go
    TEST_ASSERT_EQUAL_UINT32(3, ring.lost());
    TEST_ASSERT_EQUAL_STRING("0123456789abcd\n", take(ring, 64).c_str());
}

static void test_ring_refuses_a_line_longer_than_itself() {
    LineRing<8> ring;
    push(ring, "ok\n");
    push(ring, "much too long\n");
    TEST_ASSERT_EQUAL_UINT32(1, ring.lost());
    TEST_ASSERT_EQUAL_STRING("ok\n", take(ring, 64).c_str()); // the refused line left the ring unchanged
}

static void test_ring_takes_a_line_exactly_its_size() {
    LineRing<8> ring;
    push(ring, "a\n");
    push(ring, "123456\n\n"); // 8 bytes, two "lines": the old one goes, both new ones stay
    TEST_ASSERT_EQUAL_UINT32(1, ring.lost());
    TEST_ASSERT_EQUAL_size_t(8, ring.size());
    TEST_ASSERT_EQUAL_STRING("123456\n\n", take(ring, 64).c_str());
}

static void test_ring_wraps_around_its_end() {
    LineRing<10> ring;
    push(ring, "abcdef\n"); // 7
    TEST_ASSERT_EQUAL_STRING("abcdef\n", take(ring, 64).c_str());
    push(ring, "123456\n"); // starts at 7, wraps
    push(ring, "xy\n");
    TEST_ASSERT_EQUAL_size_t(10, ring.size());
    TEST_ASSERT_EQUAL_STRING("123456\nxy\n", take(ring, 64).c_str());
}

static void test_ring_cuts_a_line_longer_than_the_frame() {
    LineRing<64> ring;
    push(ring, "0123456789\n");
    push(ring, "z\n");
    TEST_ASSERT_EQUAL_STRING("0123", take(ring, 4).c_str()); // the ring still drains
    TEST_ASSERT_EQUAL_STRING("4567", take(ring, 4).c_str());
    TEST_ASSERT_EQUAL_STRING("89\n", take(ring, 4).c_str()); // the rest is a whole line; "z\n" does not fit after it
    TEST_ASSERT_EQUAL_STRING("z\n", take(ring, 4).c_str());
}

static void test_ring_text_without_newline_joins_the_next_push() {
    LineRing<64> ring;
    push(ring, "half ");
    push(ring, "line\n");
    TEST_ASSERT_EQUAL_STRING("half line\n", take(ring, 64).c_str());
}

static void test_ring_empty_take_and_zero_push() {
    LineRing<8> ring;
    ring.push("x", 0);
    TEST_ASSERT_TRUE(ring.empty());
    TEST_ASSERT_EQUAL_STRING("", take(ring, 8).c_str());
    TEST_ASSERT_EQUAL_UINT32(0, ring.lost());
}

// ---- Wire format ---------------------------------------------------------------------------------------------------------

static void test_text_frame_layout_is_little_endian() {
    uint8_t frame[wire::TEXT_HEADER_LEN + 3];
    const size_t length = wire::encodeText(frame, sizeof(frame), 0x1234, 0xA1B2C3D4, "hi\n", 3);
    TEST_ASSERT_EQUAL_size_t(wire::TEXT_HEADER_LEN + 3, length);
    const uint8_t expected[] = {wire::MSG_TEXT, 0x34, 0x12, 0xD4, 0xC3, 0xB2, 0xA1, 'h', 'i', '\n'};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, frame, sizeof(expected));
}

static void test_text_frame_round_trip() {
    char text[wire::MAX_TEXT];
    for (size_t i = 0; i < sizeof(text); ++i)
        text[i] = static_cast<char>('a' + i % 26);
    uint8_t frame[wire::TEXT_HEADER_LEN + wire::MAX_TEXT];
    const size_t length = wire::encodeText(frame, sizeof(frame), 65535, 7, text, sizeof(text));
    TEST_ASSERT_EQUAL_size_t(sizeof(frame), length);
    wire::Text decoded;
    TEST_ASSERT_TRUE(wire::decodeText(frame, length, decoded));
    TEST_ASSERT_EQUAL_UINT16(65535, decoded.seq);
    TEST_ASSERT_EQUAL_UINT32(7, decoded.lost);
    TEST_ASSERT_EQUAL_size_t(wire::MAX_TEXT, decoded.length);
    TEST_ASSERT_EQUAL_MEMORY(text, decoded.text, wire::MAX_TEXT);
}

static void test_text_frame_limits() {
    uint8_t frame[wire::TEXT_HEADER_LEN + wire::MAX_TEXT + 1];
    char text[wire::MAX_TEXT + 1] = {};
    TEST_ASSERT_EQUAL_size_t(0, wire::encodeText(frame, sizeof(frame), 0, 0, text, wire::MAX_TEXT + 1));    // too much text
    TEST_ASSERT_EQUAL_size_t(0, wire::encodeText(frame, wire::TEXT_HEADER_LEN + 2, 0, 0, text, 3));         // buffer too small
    TEST_ASSERT_EQUAL_size_t(wire::TEXT_HEADER_LEN, wire::encodeText(frame, sizeof(frame), 0, 0, text, 0)); // empty is legal

    wire::Text decoded;
    frame[0] = wire::MSG_TEXT;
    TEST_ASSERT_FALSE(wire::decodeText(frame, wire::TEXT_HEADER_LEN - 1, decoded)); // header cut short
    TEST_ASSERT_FALSE(wire::decodeText(frame, sizeof(frame), decoded));             // one byte more than MAX_TEXT
    frame[0] = wire::MSG_SUBSCRIBE;
    TEST_ASSERT_FALSE(wire::decodeText(frame, wire::TEXT_HEADER_LEN, decoded)); // not a TEXT frame
    TEST_ASSERT_FALSE(wire::decodeText(nullptr, 10, decoded));
}

static void test_tracker_counts_missing_frames_and_lost_lines() {
    wire::TextTracker tracker;
    wire::TextTracker::Change c = tracker.onText(5, 2); // first frame of a session: no gap known, 2 lines lost before it
    TEST_ASSERT_EQUAL_UINT16(0, c.framesMissed);
    TEST_ASSERT_EQUAL_UINT32(2, c.linesLost);
    c = tracker.onText(6, 2);
    TEST_ASSERT_EQUAL_UINT16(0, c.framesMissed);
    TEST_ASSERT_EQUAL_UINT32(0, c.linesLost);
    c = tracker.onText(9, 5); // 7 and 8 never arrived; 3 more lines lost
    TEST_ASSERT_EQUAL_UINT16(2, c.framesMissed);
    TEST_ASSERT_EQUAL_UINT32(3, c.linesLost);
}

static void test_tracker_sequence_wraps() {
    wire::TextTracker tracker;
    tracker.onText(65535, 0);
    const wire::TextTracker::Change c = tracker.onText(0, 0);
    TEST_ASSERT_EQUAL_UINT16(0, c.framesMissed);
}

static void test_tracker_reset_and_restarted_controller() {
    wire::TextTracker tracker;
    tracker.onText(100, 50);
    tracker.reset(); // new subscription: whatever comes next is a fresh start
    wire::TextTracker::Change c = tracker.onText(0, 0);
    TEST_ASSERT_EQUAL_UINT16(0, c.framesMissed);
    TEST_ASSERT_EQUAL_UINT32(0, c.linesLost);
    c = tracker.onText(1, 0);
    tracker.onText(2, 10);
    c = tracker.onText(3, 4); // counter went down without a reset: the controller restarted; count from its new value
    TEST_ASSERT_EQUAL_UINT32(4, c.linesLost);
}

// ---- Module: LogTextRing -------------------------------------------------------------------------------------------------

static std::string readFrom(const LogTextRing &ring, uint64_t from, size_t cap, uint64_t &start) {
    char out[256];
    const size_t length = ring.read(from, out, cap, start);
    return std::string(out, length);
}

static void test_text_ring_reads_from_an_offset() {
    char storage[32];
    LogTextRing ring;
    ring.attach(storage, sizeof(storage));
    ring.append("hello ", 6);
    ring.append("world\n", 6);
    uint64_t start = 99;
    TEST_ASSERT_EQUAL_STRING("hello world\n", readFrom(ring, 0, 64, start).c_str());
    TEST_ASSERT_EQUAL_UINT64(0, start);
    TEST_ASSERT_EQUAL_STRING("world\n", readFrom(ring, 6, 64, start).c_str());
    TEST_ASSERT_EQUAL_UINT64(6, start);
    TEST_ASSERT_EQUAL_STRING("wor", readFrom(ring, 6, 3, start).c_str());
    TEST_ASSERT_EQUAL_STRING("", readFrom(ring, 12, 64, start).c_str()); // caught up
    TEST_ASSERT_EQUAL_UINT64(12, start);
}

static void test_text_ring_overwrites_and_moves_a_late_reader_up() {
    char storage[8];
    LogTextRing ring;
    ring.attach(storage, sizeof(storage));
    ring.append("abcdef", 6);
    ring.append("ghijk", 5); // 11 bytes so far; the ring keeps "defghijk"
    TEST_ASSERT_EQUAL_UINT64(3, ring.begin());
    TEST_ASSERT_EQUAL_UINT64(11, ring.end());
    uint64_t start = 0;
    TEST_ASSERT_EQUAL_STRING("defghijk", readFrom(ring, 1, 64, start).c_str()); // offset 1 is gone
    TEST_ASSERT_EQUAL_UINT64(3, start);
    TEST_ASSERT_EQUAL_STRING("hijk", readFrom(ring, 7, 64, start).c_str()); // wraps inside the storage
    TEST_ASSERT_EQUAL_UINT64(7, start);
}

static void test_text_ring_reader_from_the_future_starts_over() {
    char storage[16];
    LogTextRing ring;
    ring.attach(storage, sizeof(storage));
    ring.append("abc", 3);
    uint64_t start = 0;
    TEST_ASSERT_EQUAL_STRING("abc", readFrom(ring, 500, 64, start).c_str()); // a cursor from before a module restart
    TEST_ASSERT_EQUAL_UINT64(0, start);
}

static void test_text_ring_append_longer_than_storage_keeps_the_newest() {
    char storage[4];
    LogTextRing ring;
    ring.attach(storage, sizeof(storage));
    ring.append("x", 1);
    ring.append("0123456789", 10);
    TEST_ASSERT_EQUAL_UINT64(11, ring.end());
    TEST_ASSERT_EQUAL_UINT64(7, ring.begin());
    uint64_t start = 0;
    TEST_ASSERT_EQUAL_STRING("6789", readFrom(ring, 0, 64, start).c_str());
    TEST_ASSERT_EQUAL_UINT64(7, start);
}

static void test_text_ring_tail() {
    char storage[8];
    LogTextRing ring;
    ring.attach(storage, sizeof(storage));
    ring.append("abc", 3);
    TEST_ASSERT_EQUAL_UINT64(0, ring.tail(5)); // less kept than asked for
    ring.append("defghij", 7);                 // end 10, keeps "cdefghij"
    TEST_ASSERT_EQUAL_UINT64(7, ring.tail(3));
    TEST_ASSERT_EQUAL_UINT64(2, ring.tail(100));
}

static void test_text_ring_without_storage_counts_only() {
    LogTextRing ring;
    ring.attach(nullptr, 64);
    ring.append("abc", 3);
    TEST_ASSERT_EQUAL_size_t(0, ring.capacity());
    TEST_ASSERT_EQUAL_UINT64(3, ring.end());
    uint64_t start = 0;
    TEST_ASSERT_EQUAL_STRING("", readFrom(ring, 0, 64, start).c_str());
}

static void test_text_ring_finds_the_next_line_start() {
    char storage[8];
    LogTextRing ring;
    ring.attach(storage, sizeof(storage));
    ring.append("ab\ncd\n", 6);
    TEST_ASSERT_EQUAL_UINT64(0, ring.lineStart(0));
    TEST_ASSERT_EQUAL_UINT64(3, ring.lineStart(1)); // mid-line
    TEST_ASSERT_EQUAL_UINT64(3, ring.lineStart(3)); // right after a newline
    ring.append("efg", 3);                          // end 9, keeps "b\ncd\nefg"
    TEST_ASSERT_EQUAL_UINT64(3, ring.lineStart(1)); // the oldest kept byte: what precedes it is gone
    TEST_ASSERT_EQUAL_UINT64(7, ring.lineStart(7)); // no newline from here on: as asked
}

static void test_text_ring_copy_marks_what_was_overwritten_since() {
    char storage[8];
    LogTextRing ring;
    ring.attach(storage, sizeof(storage));
    ring.append("abcdefgh", 8);
    char out[9] = {};
    ring.copy(0, out, 8);
    TEST_ASSERT_EQUAL_STRING("abcdefgh", out);
    ring.append("ijk", 3); // "abc" is gone while a reply for offsets 0..8 is still being sent
    ring.copy(0, out, 8);
    TEST_ASSERT_EQUAL_STRING("~~~defgh", out);
    char gone[3] = {};
    ring.copy(0, gone, 2); // the whole piece is gone
    TEST_ASSERT_EQUAL_STRING("~~", gone);
}

static void test_log_offset_takes_digits_only() {
    uint64_t offset = 7;
    TEST_ASSERT_TRUE(parseLogOffset("0", offset));
    TEST_ASSERT_EQUAL_UINT64(0, offset);
    TEST_ASSERT_TRUE(parseLogOffset("18446744073709551615", offset));
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, offset);
    for (const char *bad : {"", "x", "12x", "-1", " 1", "+1", "18446744073709551616"})
        TEST_ASSERT_FALSE_MESSAGE(parseLogOffset(bad, offset), bad);
    TEST_ASSERT_FALSE(parseLogOffset(nullptr, offset));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_ring_gives_lines_back_in_order);
    RUN_TEST(test_ring_take_stops_at_a_line_boundary);
    RUN_TEST(test_ring_full_drops_oldest_whole_lines);
    RUN_TEST(test_ring_drops_as_many_lines_as_needed);
    RUN_TEST(test_ring_refuses_a_line_longer_than_itself);
    RUN_TEST(test_ring_takes_a_line_exactly_its_size);
    RUN_TEST(test_ring_wraps_around_its_end);
    RUN_TEST(test_ring_cuts_a_line_longer_than_the_frame);
    RUN_TEST(test_ring_text_without_newline_joins_the_next_push);
    RUN_TEST(test_ring_empty_take_and_zero_push);
    RUN_TEST(test_text_frame_layout_is_little_endian);
    RUN_TEST(test_text_frame_round_trip);
    RUN_TEST(test_text_frame_limits);
    RUN_TEST(test_tracker_counts_missing_frames_and_lost_lines);
    RUN_TEST(test_tracker_sequence_wraps);
    RUN_TEST(test_tracker_reset_and_restarted_controller);
    RUN_TEST(test_text_ring_reads_from_an_offset);
    RUN_TEST(test_text_ring_overwrites_and_moves_a_late_reader_up);
    RUN_TEST(test_text_ring_reader_from_the_future_starts_over);
    RUN_TEST(test_text_ring_append_longer_than_storage_keeps_the_newest);
    RUN_TEST(test_text_ring_tail);
    RUN_TEST(test_text_ring_without_storage_counts_only);
    RUN_TEST(test_text_ring_finds_the_next_line_start);
    RUN_TEST(test_text_ring_copy_marks_what_was_overwritten_since);
    RUN_TEST(test_log_offset_takes_digits_only);
    return UNITY_END();
}
