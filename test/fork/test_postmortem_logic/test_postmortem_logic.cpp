// Unit tests: the pure parts of the STM32 build's fault post-mortem (fork/stm32/lib/runtime/src/gm_postmortem_logic.h).
// Host-side, no FreeRTOS or Arduino runtime: pio test -e native -f fork/test_postmortem_logic.

#include <unity.h>

#include <stdint.h>
#include <string.h>

#include <gm_postmortem_logic.cpp> // the code under test, built into this test program
#include <gm_postmortem_logic.h>

namespace pm = gm_postmortem;

void setUp() {}
void tearDown() {}

static pm::Stop hardFault() {
    pm::Stop s;
    s.reason = GM_FAULT_HARD;
    s.detail = 0xFFFFFFFDu;
    s.ipsr = 3;
    s.pc = 0x0800ABCCu;
    s.lr = 0x08001235u;
    s.cfsr = 0x00008200u;
    s.hfsr = 0x40000000u;
    s.mmfar = 0x60000000u;
    s.bfar = 0x60000000u;
    s.uptimeMs = 20123;
    return s;
}

static pm::Stop stall(uint32_t task) {
    pm::Stop s;
    s.reason = GM_FAULT_TASK_STALL;
    s.detail = task;
    s.pc = 0x08004320u;
    s.uptimeMs = 12345;
    return s;
}

static void fill(uint32_t (&w)[pm::WORDS], uint32_t value) {
    for (uint32_t &word : w)
        word = value;
}

// ---- Validity ----------------------------------------------------------------------------------------------------------------
void test_zeroed_registers_are_not_a_record() {
    uint32_t w[pm::WORDS] = {};
    TEST_ASSERT_FALSE(pm::valid(w));
}

void test_garbage_is_not_a_record() {
    uint32_t w[pm::WORDS];
    fill(w, 0xFFFFFFFFu);
    TEST_ASSERT_FALSE(pm::valid(w));
    fill(w, 0xA5A5A5A5u);
    w[pm::MAGIC] = pm::MAGIC_VALUE; // the right magic with a wrong checksum
    TEST_ASSERT_FALSE(pm::valid(w));
}

void test_a_recorded_stop_is_valid_and_any_flipped_bit_makes_it_invalid() {
    uint32_t w[pm::WORDS] = {};
    pm::record(w, hardFault());
    TEST_ASSERT_TRUE(pm::valid(w));
    for (uint8_t word = 0; word < pm::WORDS; ++word) {
        for (uint8_t bit = 0; bit < 32; ++bit) {
            w[word] ^= 1u << bit;
            TEST_ASSERT_FALSE_MESSAGE(pm::valid(w), "a flipped bit went unnoticed");
            w[word] ^= 1u << bit;
        }
    }
    TEST_ASSERT_TRUE(pm::valid(w));
}

// ---- The stop ----------------------------------------------------------------------------------------------------------------
void test_record_keeps_every_field() {
    uint32_t w[pm::WORDS] = {};
    pm::Stop s = hardFault();
    s.name0 = 0x706F6F6Cu;
    s.name1 = 0x31u;
    pm::record(w, s);
    TEST_ASSERT_EQUAL_HEX32(pm::MAGIC_VALUE, w[pm::MAGIC]);
    TEST_ASSERT_EQUAL_UINT32(GM_FAULT_HARD, w[pm::REASON]);
    TEST_ASSERT_EQUAL_HEX32(0xFFFFFFFDu, w[pm::DETAIL]);
    TEST_ASSERT_EQUAL_UINT32(3, w[pm::IPSR]);
    TEST_ASSERT_EQUAL_HEX32(0x0800ABCCu, w[pm::PC]);
    TEST_ASSERT_EQUAL_HEX32(0x08001235u, w[pm::LR]);
    TEST_ASSERT_EQUAL_HEX32(0x00008200u, w[pm::CFSR]);
    TEST_ASSERT_EQUAL_HEX32(0x40000000u, w[pm::HFSR]);
    TEST_ASSERT_EQUAL_HEX32(0x60000000u, w[pm::MMFAR]);
    TEST_ASSERT_EQUAL_HEX32(0x60000000u, w[pm::BFAR]);
    TEST_ASSERT_EQUAL_HEX32(0x706F6F6Cu, w[pm::NAME0]);
    TEST_ASSERT_EQUAL_HEX32(0x31u, w[pm::NAME1]);
    TEST_ASSERT_EQUAL_UINT32(20123, w[pm::UPTIME_MS]);
    TEST_ASSERT_EQUAL_UINT32(1, w[pm::STOPS]);
    TEST_ASSERT_EQUAL_UINT32(0, w[pm::BOOTS]);
    TEST_ASSERT_EQUAL_UINT32(0, w[pm::SEEN]);
}

void test_stops_count_on_while_no_host_has_seen_a_record() {
    uint32_t w[pm::WORDS] = {};
    pm::record(w, stall(3));
    TEST_ASSERT_TRUE(pm::onBoot(w));
    pm::record(w, hardFault()); // a restart loop: the next stop before any host looked
    TEST_ASSERT_TRUE(pm::onBoot(w));
    pm::record(w, stall(1));
    TEST_ASSERT_EQUAL_UINT32(3, w[pm::STOPS]);
    TEST_ASSERT_EQUAL_UINT32(GM_FAULT_TASK_STALL, w[pm::REASON]); // the last one's details
    TEST_ASSERT_EQUAL_UINT32(1, w[pm::DETAIL]);
    TEST_ASSERT_EQUAL_UINT32(0, w[pm::BOOTS]);
}

void test_stops_start_again_after_a_host_saw_the_record() {
    uint32_t w[pm::WORDS] = {};
    pm::record(w, stall(3));
    pm::record(w, stall(3));
    TEST_ASSERT_EQUAL_UINT32(2, w[pm::STOPS]);
    TEST_ASSERT_TRUE(pm::onBoot(w));
    pm::markSeen(w);
    pm::record(w, hardFault()); // a stop in the boot that reported
    TEST_ASSERT_EQUAL_UINT32(1, w[pm::STOPS]);
    TEST_ASSERT_EQUAL_UINT32(0, w[pm::SEEN]);
    TEST_ASSERT_TRUE(pm::valid(w));
}

void test_a_stop_over_garbage_counts_one() {
    uint32_t w[pm::WORDS];
    fill(w, 0x12345678u);
    pm::record(w, stall(0));
    TEST_ASSERT_TRUE(pm::valid(w));
    TEST_ASSERT_EQUAL_UINT32(1, w[pm::STOPS]);
}

void test_the_stop_count_saturates() {
    uint32_t w[pm::WORDS] = {};
    pm::record(w, stall(0));
    w[pm::STOPS] = UINT32_MAX;
    w[pm::CHECK] = pm::checksum(w);
    pm::record(w, stall(0));
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, w[pm::STOPS]);
}

// ---- Each boot ---------------------------------------------------------------------------------------------------------------
void test_a_boot_without_a_record_clears_and_reports_nothing() {
    uint32_t w[pm::WORDS];
    fill(w, 0xDEADBEEFu);
    TEST_ASSERT_FALSE(pm::onBoot(w));
    for (uint32_t word : w)
        TEST_ASSERT_EQUAL_HEX32(0, word);
}

void test_each_boot_counts_itself_until_a_host_sees_the_record() {
    uint32_t w[pm::WORDS] = {};
    pm::record(w, stall(2));
    TEST_ASSERT_TRUE(pm::onBoot(w));
    TEST_ASSERT_EQUAL_UINT32(1, w[pm::BOOTS]);
    TEST_ASSERT_TRUE(pm::valid(w));
    TEST_ASSERT_TRUE(pm::onBoot(w)); // reset by the pin before any terminal opened the port
    TEST_ASSERT_EQUAL_UINT32(2, w[pm::BOOTS]);
    TEST_ASSERT_TRUE(pm::valid(w));
    TEST_ASSERT_EQUAL_UINT32(GM_FAULT_TASK_STALL, w[pm::REASON]);
}

void test_the_boot_after_a_host_saw_it_clears_the_record() {
    uint32_t w[pm::WORDS] = {};
    pm::record(w, hardFault());
    TEST_ASSERT_TRUE(pm::onBoot(w));
    pm::markSeen(w);
    TEST_ASSERT_TRUE(pm::valid(w)); // kept for the rest of this boot
    TEST_ASSERT_EQUAL_UINT32(1, w[pm::SEEN]);
    TEST_ASSERT_FALSE(pm::onBoot(w));
    TEST_ASSERT_FALSE(pm::valid(w));
    TEST_ASSERT_FALSE(pm::onBoot(w));
}

void test_the_boot_count_saturates() {
    uint32_t w[pm::WORDS] = {};
    pm::record(w, stall(2));
    w[pm::BOOTS] = UINT32_MAX;
    w[pm::CHECK] = pm::checksum(w);
    TEST_ASSERT_TRUE(pm::onBoot(w));
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, w[pm::BOOTS]);
    TEST_ASSERT_TRUE(pm::valid(w));
}

void test_mark_seen_leaves_garbage_alone() {
    uint32_t w[pm::WORDS];
    fill(w, 0x0BADF00Du);
    pm::markSeen(w);
    for (uint32_t word : w)
        TEST_ASSERT_EQUAL_HEX32(0x0BADF00Du, word);
    TEST_ASSERT_FALSE(pm::valid(w));
}

// ---- Memory the stop cannot trust --------------------------------------------------------------------------------------------
static const uintptr_t RAM_LOW = 0x20000000u;
static const uintptr_t RAM_HIGH = 0x20020000u;

void test_a_frame_is_read_only_if_all_of_it_lies_in_ram() {
    TEST_ASSERT_TRUE(pm::frameReadable(RAM_LOW, RAM_LOW, RAM_HIGH));
    TEST_ASSERT_TRUE(pm::frameReadable(RAM_HIGH - 32u, RAM_LOW, RAM_HIGH));
    TEST_ASSERT_FALSE(pm::frameReadable(RAM_HIGH - 28u, RAM_LOW, RAM_HIGH));
    TEST_ASSERT_FALSE(pm::frameReadable(RAM_HIGH, RAM_LOW, RAM_HIGH));
    TEST_ASSERT_FALSE(pm::frameReadable(RAM_LOW - 4u, RAM_LOW, RAM_HIGH));
    TEST_ASSERT_FALSE(pm::frameReadable(0, RAM_LOW, RAM_HIGH));
    TEST_ASSERT_FALSE(pm::frameReadable(0xFFFFFFF0u, RAM_LOW, RAM_HIGH));
}

void test_a_frame_must_be_word_aligned() {
    TEST_ASSERT_FALSE(pm::frameReadable(RAM_LOW + 2u, RAM_LOW, RAM_HIGH));
    TEST_ASSERT_FALSE(pm::frameReadable(RAM_LOW + 1u, RAM_LOW, RAM_HIGH));
    TEST_ASSERT_TRUE(pm::frameReadable(RAM_LOW + 4u, RAM_LOW, RAM_HIGH));
}

void test_within_does_not_wrap() {
    TEST_ASSERT_FALSE(pm::within(UINTPTR_MAX - 3u, 8, 0, UINTPTR_MAX));
    TEST_ASSERT_TRUE(pm::within(RAM_HIGH - 8u, 8, RAM_LOW, RAM_HIGH));
    TEST_ASSERT_FALSE(pm::within(RAM_HIGH - 7u, 8, RAM_LOW, RAM_HIGH));
}

// ---- Names -------------------------------------------------------------------------------------------------------------------
void test_a_task_name_survives_packing() {
    uint32_t w0 = 0, w1 = 0;
    char out[9];
    pm::packName("loop", w0, w1);
    TEST_ASSERT_EQUAL_HEX32(0x706F6F6Cu, w0);
    TEST_ASSERT_EQUAL_HEX32(0, w1);
    pm::unpackName(w0, w1, out);
    TEST_ASSERT_EQUAL_STRING("loop", out);
    pm::packName("postmortem", w0, w1); // longer than 8: the first 8
    pm::unpackName(w0, w1, out);
    TEST_ASSERT_EQUAL_STRING("postmort", out);
    pm::packName("", w0, w1);
    pm::unpackName(w0, w1, out);
    TEST_ASSERT_EQUAL_STRING("", out);
}

void test_an_unprintable_name_byte_is_shown_as_underscore() {
    char out[9];
    pm::unpackName(0x0A62612Eu, 0x0000FF20u, out); // ".ab\n" " \xff"
    TEST_ASSERT_EQUAL_STRING(".ab___", out);
}

void test_every_reason_has_a_name_and_the_vector_ones_are_exceptions() {
    const char *names[] = {"assert",    "malloc", "stack-overflow", "hardfault", "busfault",   "usagefault",
                           "memmanage", "nmi",    "error-handler",  "exit",      "task-stall", "unused-vector"};
    for (uint32_t code = 1; code <= 12; ++code)
        TEST_ASSERT_EQUAL_STRING(names[code - 1], pm::reasonName(code));
    TEST_ASSERT_EQUAL_STRING("unknown", pm::reasonName(0));
    TEST_ASSERT_EQUAL_STRING("unknown", pm::reasonName(13));
    const uint32_t exceptions[] = {GM_FAULT_HARD,      GM_FAULT_BUS, GM_FAULT_USAGE,
                                   GM_FAULT_MEMMANAGE, GM_FAULT_NMI, GM_FAULT_UNUSED_VECTOR};
    for (uint32_t code : exceptions)
        TEST_ASSERT_TRUE(pm::isException(code));
    const uint32_t calls[] = {GM_FAULT_ASSERT,        GM_FAULT_MALLOC, GM_FAULT_STACK_OVERFLOW,
                              GM_FAULT_ERROR_HANDLER, GM_FAULT_EXIT,   GM_FAULT_TASK_STALL};
    for (uint32_t code : calls)
        TEST_ASSERT_FALSE(pm::isException(code));
}

void test_stalled_task_names_follow_the_watchdog_list() {
    TEST_ASSERT_EQUAL_STRING("loop", pm::stalledTaskName(task_watchdog::TASK_LOOP));
    TEST_ASSERT_EQUAL_STRING("heater", pm::stalledTaskName(task_watchdog::TASK_HEATER));
    TEST_ASSERT_EQUAL_STRING("tc", pm::stalledTaskName(task_watchdog::TASK_THERMOCOUPLE));
    TEST_ASSERT_EQUAL_STRING("adc", pm::stalledTaskName(task_watchdog::TASK_ADC));
    TEST_ASSERT_EQUAL_STRING("pump", pm::stalledTaskName(task_watchdog::TASK_PUMP));
    TEST_ASSERT_EQUAL_STRING("brew", pm::stalledTaskName(task_watchdog::TASK_BREW_SWITCH));
    TEST_ASSERT_EQUAL_STRING("steam", pm::stalledTaskName(task_watchdog::TASK_STEAM_SWITCH));
    TEST_ASSERT_EQUAL_STRING("supervisor", pm::stalledTaskName(task_watchdog::TASK_COUNT));
    TEST_ASSERT_EQUAL_STRING("supervisor", pm::stalledTaskName(200));
}

// ---- The report --------------------------------------------------------------------------------------------------------------
static char buffer[pm::MAX_TEXT + 1];

static const char *line(uint8_t index, uint32_t nowMs, uint32_t flags, const uint32_t *record) {
    pm::Line l(buffer, sizeof(buffer));
    pm::formatLine(l, index, nowMs, flags, record);
    TEST_ASSERT_FALSE(l.truncated());
    return l.c_str();
}

void test_the_reset_line_names_each_flag() {
    TEST_ASSERT_EQUAL_STRING("[812][I][boot] reset=iwdg,pin csr=0x24000000",
                             line(0, 812, pm::RESET_IWDG | pm::RESET_PIN, nullptr));
    TEST_ASSERT_EQUAL_STRING("[1][I][boot] reset=por,bor,pin csr=0x0e000000",
                             line(0, 1, pm::RESET_POR | pm::RESET_BOR | pm::RESET_PIN, nullptr));
    TEST_ASSERT_EQUAL_STRING("[0][I][boot] reset=none csr=0x00000000", line(0, 0, 0, nullptr));
    TEST_ASSERT_EQUAL_STRING("[7][I][boot] reset=iwdg,wwdg,software,lowpower,por,bor,pin csr=0xfe000000",
                             line(0, 7, pm::RESET_FLAGS, nullptr));
}

void test_without_a_record_the_report_says_so_in_two_lines() {
    TEST_ASSERT_EQUAL_UINT8(2, pm::lineCount(nullptr));
    TEST_ASSERT_EQUAL_STRING("[900][I][boot] stop=none", line(1, 900, pm::RESET_POR, nullptr));
}

void test_a_task_stall_names_the_task_and_where_the_stop_was_called() {
    uint32_t w[pm::WORDS] = {};
    pm::record(w, stall(task_watchdog::TASK_ADC));
    pm::onBoot(w);
    TEST_ASSERT_EQUAL_UINT8(2, pm::lineCount(w));
    TEST_ASSERT_EQUAL_STRING("[900][E][boot] stop=task-stall code=11 count=1 boots=1 upms=12345 ipsr=0 task=adc at=0x08004320",
                             line(1, 900, pm::RESET_IWDG | pm::RESET_PIN, w));
}

void test_a_hardfault_gets_a_third_line_with_its_registers() {
    uint32_t w[pm::WORDS] = {};
    pm::record(w, hardFault());
    pm::onBoot(w);
    TEST_ASSERT_EQUAL_UINT8(3, pm::lineCount(w));
    TEST_ASSERT_EQUAL_STRING("[5][E][boot] stop=hardfault code=4 count=1 boots=1 upms=20123 ipsr=3", line(1, 5, 0, w));
    TEST_ASSERT_EQUAL_STRING("[5][E][boot] pc=0x0800abcc lr=0x08001235 exc=0xfffffffd cfsr=0x00008200 hfsr=0x40000000 "
                             "mmfar=0x60000000 bfar=0x60000000",
                             line(2, 5, 0, w));
}

void test_a_stack_overflow_names_the_task() {
    uint32_t w[pm::WORDS] = {};
    pm::Stop s;
    s.reason = GM_FAULT_STACK_OVERFLOW;
    s.ipsr = 14;
    s.pc = 0x08009000u;
    pm::packName("heater", s.name0, s.name1);
    pm::record(w, s);
    pm::onBoot(w);
    TEST_ASSERT_EQUAL_STRING("[5][E][boot] stop=stack-overflow code=3 count=1 boots=1 upms=0 ipsr=14 name=heater at=0x08009000",
                             line(1, 5, 0, w));
}

void test_a_fault_on_a_stack_guard_names_the_stack() {
    uint32_t w[pm::WORDS] = {};
    pm::Stop s;
    s.reason = GM_FAULT_MEMMANAGE;
    s.ipsr = 4;
    s.cfsr = 0x00000092u; // DACCVIOL, MSTKERR, MMARVALID
    s.mmfar = 0x20009a40u;
    pm::packName("loop", s.name0, s.name1);
    pm::record(w, s);
    pm::onBoot(w);
    TEST_ASSERT_EQUAL_UINT8(3, pm::lineCount(w));
    TEST_ASSERT_EQUAL_STRING("[5][E][boot] stop=memmanage code=7 count=1 boots=1 upms=0 ipsr=4 guard=loop", line(1, 5, 0, w));
    TEST_ASSERT_EQUAL_STRING("[5][E][boot] pc=0x00000000 lr=0x00000000 exc=0x00000000 cfsr=0x00000092 hfsr=0x00000000 "
                             "mmfar=0x20009a40 bfar=0x00000000",
                             line(2, 5, 0, w));
}

void test_an_exception_without_a_guard_name_prints_none() {
    uint32_t w[pm::WORDS] = {};
    pm::Stop s;
    s.reason = GM_FAULT_USAGE;
    s.ipsr = 6;
    s.cfsr = 0x02000000u; // DIVBYZERO
    pm::record(w, s);
    pm::onBoot(w);
    TEST_ASSERT_EQUAL_STRING("[5][E][boot] stop=usagefault code=6 count=1 boots=1 upms=0 ipsr=6", line(1, 5, 0, w));
}

void test_a_frame_that_could_not_be_stacked_is_not_read() {
    TEST_ASSERT_TRUE(pm::frameStacked(0));
    TEST_ASSERT_TRUE(pm::frameStacked(0x00000082u));  // a load or store refused, the frame pushed
    TEST_ASSERT_TRUE(pm::frameStacked(0x02000000u));  // DIVBYZERO
    TEST_ASSERT_FALSE(pm::frameStacked(0x00000092u)); // MSTKERR: the push onto the guard failed
    TEST_ASSERT_FALSE(pm::frameStacked(0x00001000u)); // STKERR: the push hit a bus error
}

void test_the_longest_lines_fit() {
    uint32_t w[pm::WORDS];
    fill(w, UINT32_MAX);
    w[pm::REASON] = GM_FAULT_STACK_OVERFLOW;
    w[pm::NAME0] = 0x41414141u;
    w[pm::NAME1] = 0x41414141u;
    TEST_ASSERT_LESS_OR_EQUAL(pm::MAX_TEXT, strlen(line(1, UINT32_MAX, UINT32_MAX, w)));
    w[pm::REASON] = GM_FAULT_UNUSED_VECTOR;
    TEST_ASSERT_LESS_OR_EQUAL(pm::MAX_TEXT, strlen(line(1, UINT32_MAX, UINT32_MAX, w)));
    w[pm::REASON] = GM_FAULT_MEMMANAGE; // with a guard name
    TEST_ASSERT_LESS_OR_EQUAL(pm::MAX_TEXT, strlen(line(1, UINT32_MAX, UINT32_MAX, w)));
    TEST_ASSERT_LESS_OR_EQUAL(pm::MAX_TEXT, strlen(line(2, UINT32_MAX, UINT32_MAX, w)));
    TEST_ASSERT_LESS_OR_EQUAL(pm::MAX_TEXT, strlen(line(0, UINT32_MAX, UINT32_MAX, w)));
    // gm_usb_try_write needs the line plus CR LF to fit the 255-byte transmit queue.
    TEST_ASSERT_LESS_OR_EQUAL(253, pm::MAX_TEXT);
}

// ---- Pacing ------------------------------------------------------------------------------------------------------------------
void test_nothing_is_sent_without_a_host() {
    pm::Pacer p;
    TEST_ASSERT_FALSE(p.poll(false, 3));
    TEST_ASSERT_FALSE(p.poll(false, 3));
}

void test_a_line_without_room_is_tried_again_at_the_next_poll() {
    pm::Pacer p;
    TEST_ASSERT_TRUE(p.poll(true, 3));
    TEST_ASSERT_EQUAL_UINT8(0, p.next());
    p.written();
    TEST_ASSERT_TRUE(p.poll(true, 3));
    TEST_ASSERT_EQUAL_UINT8(1, p.next()); // no room: not written
    TEST_ASSERT_TRUE(p.poll(true, 3));
    TEST_ASSERT_EQUAL_UINT8(1, p.next());
    p.written();
    TEST_ASSERT_TRUE(p.poll(true, 3));
    TEST_ASSERT_EQUAL_UINT8(2, p.next());
    p.written();
    TEST_ASSERT_FALSE(p.poll(true, 3)); // all sent: nothing more while the port stays open
    TEST_ASSERT_FALSE(p.poll(true, 3));
}

void test_each_time_a_terminal_opens_the_port_the_report_starts_again() {
    pm::Pacer p;
    for (int i = 0; i < 2; ++i) {
        TEST_ASSERT_TRUE(p.poll(true, 2));
        p.written();
    }
    TEST_ASSERT_FALSE(p.poll(true, 2));
    TEST_ASSERT_FALSE(p.poll(false, 2)); // closed
    TEST_ASSERT_TRUE(p.poll(true, 2));   // opened again
    TEST_ASSERT_EQUAL_UINT8(0, p.next());
}

void test_a_port_closed_halfway_starts_the_report_again() {
    pm::Pacer p;
    TEST_ASSERT_TRUE(p.poll(true, 3));
    p.written();
    TEST_ASSERT_FALSE(p.poll(false, 3));
    TEST_ASSERT_TRUE(p.poll(true, 3));
    TEST_ASSERT_EQUAL_UINT8(0, p.next());
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_zeroed_registers_are_not_a_record);
    RUN_TEST(test_garbage_is_not_a_record);
    RUN_TEST(test_a_recorded_stop_is_valid_and_any_flipped_bit_makes_it_invalid);
    RUN_TEST(test_record_keeps_every_field);
    RUN_TEST(test_stops_count_on_while_no_host_has_seen_a_record);
    RUN_TEST(test_stops_start_again_after_a_host_saw_the_record);
    RUN_TEST(test_a_stop_over_garbage_counts_one);
    RUN_TEST(test_the_stop_count_saturates);
    RUN_TEST(test_a_boot_without_a_record_clears_and_reports_nothing);
    RUN_TEST(test_each_boot_counts_itself_until_a_host_sees_the_record);
    RUN_TEST(test_the_boot_after_a_host_saw_it_clears_the_record);
    RUN_TEST(test_the_boot_count_saturates);
    RUN_TEST(test_mark_seen_leaves_garbage_alone);
    RUN_TEST(test_a_frame_is_read_only_if_all_of_it_lies_in_ram);
    RUN_TEST(test_a_frame_must_be_word_aligned);
    RUN_TEST(test_within_does_not_wrap);
    RUN_TEST(test_a_task_name_survives_packing);
    RUN_TEST(test_an_unprintable_name_byte_is_shown_as_underscore);
    RUN_TEST(test_every_reason_has_a_name_and_the_vector_ones_are_exceptions);
    RUN_TEST(test_stalled_task_names_follow_the_watchdog_list);
    RUN_TEST(test_the_reset_line_names_each_flag);
    RUN_TEST(test_without_a_record_the_report_says_so_in_two_lines);
    RUN_TEST(test_a_task_stall_names_the_task_and_where_the_stop_was_called);
    RUN_TEST(test_a_hardfault_gets_a_third_line_with_its_registers);
    RUN_TEST(test_a_stack_overflow_names_the_task);
    RUN_TEST(test_a_fault_on_a_stack_guard_names_the_stack);
    RUN_TEST(test_an_exception_without_a_guard_name_prints_none);
    RUN_TEST(test_a_frame_that_could_not_be_stacked_is_not_read);
    RUN_TEST(test_the_longest_lines_fit);
    RUN_TEST(test_nothing_is_sent_without_a_host);
    RUN_TEST(test_a_line_without_room_is_tried_again_at_the_next_poll);
    RUN_TEST(test_each_time_a_terminal_opens_the_port_the_report_starts_again);
    RUN_TEST(test_a_port_closed_halfway_starts_the_report_again);
    return UNITY_END();
}
