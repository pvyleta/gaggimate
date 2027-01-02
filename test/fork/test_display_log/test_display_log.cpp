// Unit tests: the hardware-free parts of the display's own log (fork/display/DisplayLogText.h and MachineLog.h,
// display-log.md): passwords left out, the text kept over a restart, when the log goes to flash, and the machine's readings.
// Host-side, no Arduino runtime: pio test -e native -f fork/test_display_log.

#include <unity.h>

#include <cstdio>
#include <string>
#include <vector>

#include <DisplayLogText.h>
#include <MachineLog.h>

void setUp() {}
void tearDown() {}

template <size_t CAP = 320> static std::string clean(const char *text) {
    char line[CAP];
    const size_t length = gm::cleanLogLine(line, sizeof(line), snprintf(line, sizeof(line), "%s", text));
    TEST_ASSERT_EQUAL_size_t(strlen(line), length);
    return line;
}

// ---- Lines -------------------------------------------------------------------------------------------------------------

static void test_a_line_stays_and_loses_its_carriage_return() {
    TEST_ASSERT_EQUAL_STRING("[ 12][I] Home WiFi is lost\n", clean("[ 12][I] Home WiFi is lost\r\n").c_str());
    TEST_ASSERT_EQUAL_STRING("", clean("").c_str());
}

static void test_a_password_is_left_out() {
    TEST_ASSERT_EQUAL_STRING("[I]   Password: ***\n", clean("[I]   Password: hunter22\r\n").c_str());
    TEST_ASSERT_EQUAL_STRING("wifiPassword= ***\n", clean("wifiPassword=a&ssid=b\n").c_str());
    TEST_ASSERT_EQUAL_STRING("{\"password\": ***\n", clean("{\"password\":\"x\"}\n").c_str());
    TEST_ASSERT_EQUAL_STRING("PASSPHRASE : ***\n", clean("PASSPHRASE : x\n").c_str());
}

static void test_a_line_about_a_password_stays() {
    TEST_ASSERT_EQUAL_STRING("wrong password\n", clean("wrong password\r\n").c_str());
    TEST_ASSERT_EQUAL_STRING("password changed, ch: 6\n", clean("password changed, ch: 6\n").c_str());
}

static void test_a_long_line_is_cut_and_still_ends() {
    TEST_ASSERT_EQUAL_STRING("0123456789ABCD\n", clean<16>("0123456789ABCDEFGHIJ\r\n").c_str());
}

static void test_a_password_at_the_end_of_the_buffer_is_left_out() {
    const std::string line = clean<16>("....Password: hunter22\n");
    TEST_ASSERT_TRUE(line.find("hunt") == std::string::npos);
    TEST_ASSERT_TRUE(line.back() == '\n');
}

// ---- Text kept over a restart ------------------------------------------------------------------------------------------

using Kept = gm::KeptText<8>;

static std::string textOf(const Kept &kept) {
    std::string text;
    kept.read([&text](const char *piece, size_t length) { text.append(piece, length); });
    return text;
}

static void test_kept_text_holds_the_newest_bytes() {
    Kept kept;
    kept.clear();
    TEST_ASSERT_EQUAL_STRING("", textOf(kept).c_str());
    kept.append("abc", 3);
    TEST_ASSERT_EQUAL_STRING("abc", textOf(kept).c_str());
    kept.append("defghij", 7);
    TEST_ASSERT_EQUAL_STRING("cdefghij", textOf(kept).c_str());
    kept.append("0123456789", 10);
    TEST_ASSERT_EQUAL_STRING("23456789", textOf(kept).c_str());
}

static void test_kept_text_forgets_what_was_saved() {
    Kept kept;
    kept.clear();
    kept.append("abcdefghij", 10);
    kept.keepNewest(3);
    TEST_ASSERT_EQUAL_STRING("hij", textOf(kept).c_str());
    kept.keepNewest(100);
    TEST_ASSERT_EQUAL_STRING("hij", textOf(kept).c_str());
    kept.append("k", 1);
    TEST_ASSERT_EQUAL_STRING("hijk", textOf(kept).c_str());
    kept.keepNewest(0);
    TEST_ASSERT_EQUAL_STRING("", textOf(kept).c_str());
}

static void test_noise_after_a_power_off_is_not_taken_for_text() {
    for (const int fill : {0x00, 0xFF, 0x5A}) {
        Kept kept;
        memset(static_cast<void *>(&kept), fill, sizeof(kept));
        TEST_ASSERT_FALSE(kept.valid());
    }
    Kept kept;
    kept.clear();
    kept.append("abc", 3);
    TEST_ASSERT_TRUE(kept.valid());
    kept.head ^= 4;
    TEST_ASSERT_FALSE(kept.valid());
}

// ---- When it is saved --------------------------------------------------------------------------------------------------

using Timer = gm::LogSaveTimer;
static constexpr unsigned long UNTOUCHED = 1000000;
static constexpr unsigned long QUIET = Timer::REPORT_OVER_MS; // since the controller's last report

static void test_it_saves_once_a_minute_and_sooner_with_much_text() {
    Timer timer;
    timer.saved(1000);
    TEST_ASSERT_FALSE(timer.isDue(1000 + Timer::INTERVAL_MS - 1, 10, false, UNTOUCHED, QUIET));
    TEST_ASSERT_TRUE(timer.isDue(1000 + Timer::INTERVAL_MS, 10, false, UNTOUCHED, QUIET));
    TEST_ASSERT_FALSE(timer.isDue(1000 + Timer::INTERVAL_MS, 0, false, UNTOUCHED, QUIET));
    TEST_ASSERT_FALSE(timer.isDue(1000 + Timer::SOONEST_MS - 1, Timer::MUCH_BYTES, false, UNTOUCHED, QUIET));
    TEST_ASSERT_TRUE(timer.isDue(1000 + Timer::SOONEST_MS, Timer::MUCH_BYTES, false, UNTOUCHED, QUIET));
}

static void test_it_waits_for_a_shot_and_for_the_finger_but_not_for_ever() {
    Timer timer;
    timer.saved(0);
    TEST_ASSERT_FALSE(timer.isDue(10 * Timer::TOUCH_WAIT_MS, 10, true, UNTOUCHED, QUIET));
    TEST_ASSERT_FALSE(timer.isDue(Timer::INTERVAL_MS, 10, false, 0, QUIET));
    TEST_ASSERT_TRUE(timer.isDue(Timer::INTERVAL_MS, 10, false, Timer::TOUCH_MS, QUIET));
    TEST_ASSERT_TRUE(timer.isDue(Timer::TOUCH_WAIT_MS, 10, false, 0, QUIET));
}

static void test_it_saves_between_two_reports_of_the_controller() {
    Timer timer;
    timer.saved(0);
    const auto due = [&timer](unsigned long sinceReport) {
        return timer.isDue(Timer::INTERVAL_MS, 10, false, UNTOUCHED, sinceReport);
    };
    TEST_ASSERT_FALSE(due(0));
    TEST_ASSERT_FALSE(due(999));
    TEST_ASSERT_TRUE(due(1000));
    TEST_ASSERT_TRUE(due(4999));
    TEST_ASSERT_FALSE(due(5000));
    TEST_ASSERT_FALSE(due(10000)); // the next report is due
    TEST_ASSERT_TRUE(due(11000));  // no reports come
}

static void test_text_without_a_pause_does_not_hold_a_save_up_for_ever() {
    Timer timer;
    timer.saved(0);
    TEST_ASSERT_FALSE(timer.isDue(Timer::REPORT_WAIT_MS - 1, 10, false, UNTOUCHED, 0));
    TEST_ASSERT_TRUE(timer.isDue(Timer::REPORT_WAIT_MS, 10, false, UNTOUCHED, 0));
}

static void test_it_saves_across_the_wrap_of_millis() {
    Timer timer;
    timer.saved(0UL - 1000);
    TEST_ASSERT_FALSE(timer.isDue(Timer::INTERVAL_MS - 1001, 10, false, UNTOUCHED, QUIET));
    TEST_ASSERT_TRUE(timer.isDue(Timer::INTERVAL_MS - 1000, 10, false, UNTOUCHED, QUIET));
}

// ---- The command over USB ----------------------------------------------------------------------------------------------

static int found(const char *typed) {
    gm::WordWatch watch("SHOWLOG\n");
    int count = 0;
    for (; *typed != '\0'; ++typed)
        count += watch.take(*typed) ? 1 : 0;
    return count;
}

static void test_the_command_is_found_among_other_characters() {
    TEST_ASSERT_EQUAL_INT(1, found("SHOWLOG\n"));
    TEST_ASSERT_EQUAL_INT(2, found("xxSHOWLOG\nIMPROVSHSHOWLOG\n"));
    TEST_ASSERT_EQUAL_INT(0, found("SHOWLO\nSHOWLOG"));
}

// ---- The machine's readings --------------------------------------------------------------------------------------------

static constexpr const char *BREW = "Brew";
static constexpr const char *STANDBY = "Standby";

struct Machine {
    gm::MachineLog log;
    uint32_t nowMs = 5000;
    std::vector<std::string> lines;

    void run(int seconds, const gm::MachineReading &reading) {
        lines.clear();
        for (int i = 0; i < seconds * 10; ++i, nowMs += 100)
            if (const char *line = log.update(reading, nowMs))
                lines.emplace_back(line);
    }
};

static const gm::MachineReading SHOT = {BREW, false, true, 93.1f, 93.0f, 99.0f, 45.4f, 9.012f, 62.0f, 2.311f};
static const gm::MachineReading WAITING = {BREW, false, false, 93.0f, 93.0f, 99.0f, 5.0f, 0.0f, 0.0f, 0.0f};
static const gm::MachineReading OFF = {STANDBY, true, false, 60.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};

static void test_a_shot_is_read_every_second() {
    Machine m;
    m.run(12, SHOT);
    TEST_ASSERT_EQUAL_size_t(2, m.lines.size());
    TEST_ASSERT_EQUAL_STRING(
        "Brew on, 1 s, target 93.0 (99.0), C/heater/bar/pump/ml/s: 93.1/45/9.01/62/2.31 93.1/45/9.01/62/2.31 "
        "93.1/45/9.01/62/2.31 93.1/45/9.01/62/2.31 93.1/45/9.01/62/2.31 93.1/45/9.01/62/2.31",
        m.lines[0].c_str());
}

static void test_the_minute_after_a_shot_too_then_every_10_seconds() {
    Machine m;
    m.run(3, SHOT);
    m.run(59, WAITING);
    TEST_ASSERT_EQUAL_size_t(10, m.lines.size()); // the shot's rest, and nine of six readings
    TEST_ASSERT_EQUAL_STRING("Brew on, 1 s", m.lines[0].substr(0, 12).c_str());
    TEST_ASSERT_EQUAL_STRING("Brew, 1 s, target", m.lines[1].substr(0, 17).c_str());
    m.run(10, WAITING); // the last readings of that minute
    m.run(600, WAITING);
    TEST_ASSERT_EQUAL_size_t(10, m.lines.size());
    TEST_ASSERT_EQUAL_STRING("Brew, 10 s, target", m.lines[0].substr(0, 18).c_str());
}

static void test_a_new_target_starts_a_new_line() {
    Machine m;
    m.run(3, SHOT);
    gm::MachineReading warmer = SHOT;
    warmer.targetC = 96.0f;
    warmer.setpointC = 102.0f;
    m.run(7, warmer);
    TEST_ASSERT_EQUAL_size_t(2, m.lines.size());
    TEST_ASSERT_EQUAL_STRING("target 93.0 (99.0)", m.lines[0].substr(14, 18).c_str());
    TEST_ASSERT_EQUAL_STRING("target 96.0 (102.0)", m.lines[1].substr(14, 19).c_str());
}

static void test_a_lost_link_ends_the_line() {
    Machine m;
    m.run(3, SHOT);
    TEST_ASSERT_EQUAL_size_t(0, m.lines.size());
    const char *line = m.log.flush();
    TEST_ASSERT_NOT_NULL(line);
    TEST_ASSERT_EQUAL_STRING("Brew on, 1 s", std::string(line).substr(0, 12).c_str());
    TEST_ASSERT_NULL(m.log.flush());
    m.run(6, SHOT);
    TEST_ASSERT_EQUAL_size_t(1, m.lines.size());
}

static void test_standby_is_read_once_a_minute() {
    Machine m;
    m.run(3600, OFF);
    TEST_ASSERT_EQUAL_size_t(10, m.lines.size());
    TEST_ASSERT_EQUAL_STRING("Standby, 60 s, target 0.0 (0.0)", m.lines[0].substr(0, 31).c_str());
}

static void test_a_line_of_readings_fits_the_log() {
    Machine m;
    m.run(6, {"Other mode", false, true, -100.5f, 150.0f, 150.0f, 100.0f, 12.34f, 100.0f, -10.25f});
    TEST_ASSERT_EQUAL_size_t(1, m.lines.size());
    TEST_ASSERT_LESS_THAN_size_t(319 - 70, m.lines[0].size()); // 70: what the log puts in front
    TEST_ASSERT_EQUAL_STRING("/-10.25", m.lines[0].substr(m.lines[0].size() - 7).c_str());
}

// ---- The controller's warnings -----------------------------------------------------------------------------------------

static std::vector<std::string> pick(gm::WarningPicker &picker, const std::string &text, uint32_t nowMs) {
    std::vector<std::string> lines;
    picker.take(text.data(), text.size(), nowMs, [&](const char *line) { lines.emplace_back(line); });
    return lines;
}

static void test_warnings_and_errors_are_picked_also_in_pieces() {
    gm::WarningPicker picker;
    const auto lines = pick(picker, "[12][I][Heater] PID [1][W] x\r\n[13][W][Adc] slow\r\n[E] no time\r\n[14][E][Boiler] ho", 0);
    TEST_ASSERT_EQUAL_size_t(1, lines.size());
    TEST_ASSERT_EQUAL_STRING("[13][W][Adc] slow", lines[0].c_str());
    const auto rest = pick(picker, "t\r\n", 0);
    TEST_ASSERT_EQUAL_size_t(1, rest.size());
    TEST_ASSERT_EQUAL_STRING("[14][E][Boiler] hot", rest[0].c_str());
}

static void test_a_repeated_warning_comes_once_a_minute() {
    gm::WarningPicker picker;
    int count = 0;
    for (uint32_t ms = 0; ms < 120000; ms += 250)
        count += static_cast<int>(pick(picker, "[" + std::to_string(ms) + "][W][C] Error state: 65\r\n", ms).size());
    TEST_ASSERT_EQUAL_INT(2, count);
    // More different ones than it remembers: the oldest is forgotten
    for (int i = 0; i < 9; ++i)
        TEST_ASSERT_EQUAL_size_t(1, pick(picker, "[1][W][C] " + std::to_string(i) + "\r\n", 130000 + i).size());
    TEST_ASSERT_EQUAL_size_t(0, pick(picker, "[1][W][C] 8\r\n", 130010).size());
    TEST_ASSERT_EQUAL_size_t(1, pick(picker, "[1][W][C] 0\r\n", 130010).size());
}

// ---- The display's state -----------------------------------------------------------------------------------------------

static void test_the_state_is_written_when_it_changes_and_seldom_otherwise() {
    gm::StateTimer timer;
    TEST_ASSERT_TRUE(timer.isDue(5000, 0, true, true, false));
    TEST_ASSERT_FALSE(timer.isDue(604999, 0, true, true, false));
    TEST_ASSERT_TRUE(timer.isDue(605000, 0, true, true, false));
    TEST_ASSERT_TRUE(timer.isDue(610000, 1, false, true, false));
    TEST_ASSERT_TRUE(timer.isDue(910000, 1, false, true, false));
    TEST_ASSERT_TRUE(timer.isDue(915000, 1, false, false, false)); // the home Wi-Fi is lost
    TEST_ASSERT_FALSE(timer.isDue(974999, 1, false, false, false));
    TEST_ASSERT_TRUE(timer.isDue(975000, 1, false, false, false));
    TEST_ASSERT_TRUE(timer.isDue(980000, 1, false, false, true));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_a_line_stays_and_loses_its_carriage_return);
    RUN_TEST(test_a_password_is_left_out);
    RUN_TEST(test_a_line_about_a_password_stays);
    RUN_TEST(test_a_long_line_is_cut_and_still_ends);
    RUN_TEST(test_a_password_at_the_end_of_the_buffer_is_left_out);
    RUN_TEST(test_kept_text_holds_the_newest_bytes);
    RUN_TEST(test_kept_text_forgets_what_was_saved);
    RUN_TEST(test_noise_after_a_power_off_is_not_taken_for_text);
    RUN_TEST(test_it_saves_once_a_minute_and_sooner_with_much_text);
    RUN_TEST(test_it_waits_for_a_shot_and_for_the_finger_but_not_for_ever);
    RUN_TEST(test_it_saves_between_two_reports_of_the_controller);
    RUN_TEST(test_text_without_a_pause_does_not_hold_a_save_up_for_ever);
    RUN_TEST(test_it_saves_across_the_wrap_of_millis);
    RUN_TEST(test_the_command_is_found_among_other_characters);
    RUN_TEST(test_a_shot_is_read_every_second);
    RUN_TEST(test_the_minute_after_a_shot_too_then_every_10_seconds);
    RUN_TEST(test_a_new_target_starts_a_new_line);
    RUN_TEST(test_a_lost_link_ends_the_line);
    RUN_TEST(test_standby_is_read_once_a_minute);
    RUN_TEST(test_a_line_of_readings_fits_the_log);
    RUN_TEST(test_warnings_and_errors_are_picked_also_in_pieces);
    RUN_TEST(test_a_repeated_warning_comes_once_a_minute);
    RUN_TEST(test_the_state_is_written_when_it_changes_and_seldom_otherwise);
    return UNITY_END();
}
