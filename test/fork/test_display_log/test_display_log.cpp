// Unit tests: the hardware-free parts of the display's own log (fork/display/DisplayLogText.h, display-log.md): passwords
// left out, the text kept over a restart, and when the log goes to flash.
// Host-side, no Arduino runtime: pio test -e native -f fork/test_display_log.

#include <unity.h>

#include <cstdio>
#include <string>

#include <DisplayLogText.h>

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

static void test_it_saves_once_a_minute_and_sooner_with_much_text() {
    Timer timer;
    timer.saved(1000);
    TEST_ASSERT_FALSE(timer.isDue(1000 + Timer::INTERVAL_MS - 1, 10, false, UNTOUCHED));
    TEST_ASSERT_TRUE(timer.isDue(1000 + Timer::INTERVAL_MS, 10, false, UNTOUCHED));
    TEST_ASSERT_FALSE(timer.isDue(1000 + Timer::INTERVAL_MS, 0, false, UNTOUCHED));
    TEST_ASSERT_FALSE(timer.isDue(1000 + Timer::SOONEST_MS - 1, Timer::MUCH_BYTES, false, UNTOUCHED));
    TEST_ASSERT_TRUE(timer.isDue(1000 + Timer::SOONEST_MS, Timer::MUCH_BYTES, false, UNTOUCHED));
}

static void test_it_waits_for_a_shot_and_for_the_finger_but_not_for_ever() {
    Timer timer;
    timer.saved(0);
    TEST_ASSERT_FALSE(timer.isDue(10 * Timer::TOUCH_WAIT_MS, 10, true, UNTOUCHED));
    TEST_ASSERT_FALSE(timer.isDue(Timer::INTERVAL_MS, 10, false, 0));
    TEST_ASSERT_TRUE(timer.isDue(Timer::INTERVAL_MS, 10, false, Timer::TOUCH_MS));
    TEST_ASSERT_TRUE(timer.isDue(Timer::TOUCH_WAIT_MS, 10, false, 0));
}

static void test_it_saves_across_the_wrap_of_millis() {
    Timer timer;
    timer.saved(0UL - 1000);
    TEST_ASSERT_FALSE(timer.isDue(Timer::INTERVAL_MS - 1001, 10, false, UNTOUCHED));
    TEST_ASSERT_TRUE(timer.isDue(Timer::INTERVAL_MS - 1000, 10, false, UNTOUCHED));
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
    RUN_TEST(test_it_saves_across_the_wrap_of_millis);
    RUN_TEST(test_the_command_is_found_among_other_characters);
    return UNITY_END();
}
