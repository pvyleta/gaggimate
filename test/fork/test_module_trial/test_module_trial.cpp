// The module keeps a new image of its own only once it runs healthy, and otherwise rolls it back (fork/display/ModuleTrial.h,
// ModuleRollback.cpp, #148). This suite pins how the start is read from the image's state, what counts as healthy, when
// the image is kept or rolled back, and the line that reports a rolled-back image.
#include <unity.h>

#include <cstring>

#include <ModuleTrial.h>

void setUp() {}
void tearDown() {}

namespace {

using namespace gm::trial;

// On the home Wi-Fi, web server up, loop running, no update: what a good image shows.
Health healthy() {
    Health h;
    h.homeWifiSet = true;
    h.homeWifiJoined = true;
    h.webServer = true;
    h.loopRunning = true;
    return h;
}

void assertDecision(Verdict verdict, Fault fault, const Decision &decision) {
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(verdict), static_cast<uint8_t>(decision.verdict));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fault), static_cast<uint8_t>(decision.fault));
}

void assertStart(Start expected, Start actual) {
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(expected), static_cast<uint8_t>(actual));
}

// --- the start ---------------------------------------------------------------------------------------------------------

void test_an_image_pending_verify_runs_on_trial() {
    assertStart(Start::OnTrial, classifyStart(true, gm::MODULE_IMAGE_PENDING_VERIFY, true));
}

void test_an_image_pending_verify_with_nothing_to_go_back_to_is_kept_at_once() {
    assertStart(Start::NoFallback, classifyStart(true, gm::MODULE_IMAGE_PENDING_VERIFY, false));
}

// An update writes the image as new; a bootloader built with rollback moves it to pending verify before it boots it.
void test_an_image_still_new_shows_a_bootloader_without_rollback() {
    assertStart(Start::NoRollback, classifyStart(true, gm::MODULE_IMAGE_NEW, true));
    assertStart(Start::NoRollback, classifyStart(true, gm::MODULE_IMAGE_NEW, false));
}

void test_a_kept_or_usb_written_image_is_not_on_trial() {
    assertStart(Start::NotOnTrial, classifyStart(true, gm::MODULE_IMAGE_VALID, true));
    assertStart(Start::NotOnTrial, classifyStart(true, gm::MODULE_IMAGE_UNDEFINED, false));
}

void test_an_unknown_or_unreadable_state_is_left_alone() {
    assertStart(Start::Unknown, classifyStart(false, gm::MODULE_IMAGE_PENDING_VERIFY, true));
    assertStart(Start::Unknown, classifyStart(true, gm::MODULE_IMAGE_INVALID, true));
    assertStart(Start::Unknown, classifyStart(true, gm::MODULE_IMAGE_ABORTED, true));
    assertStart(Start::Unknown, classifyStart(true, 5, true));
}

// --- what counts as healthy --------------------------------------------------------------------------------------------

void test_a_good_image_has_no_fault() { TEST_ASSERT_EQUAL_UINT8(0, static_cast<uint8_t>(firstFault(healthy()))); }

void test_with_home_wifi_saved_the_station_must_be_joined() {
    Health h = healthy();
    h.homeWifiJoined = false;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(Fault::NoHomeWifi), static_cast<uint8_t>(firstFault(h)));
    // Its own access point, opened after it missed the home Wi-Fi at the start, is no substitute: no download comes
    // through it.
    h.accessPoint = true;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(Fault::NoHomeWifi), static_cast<uint8_t>(firstFault(h)));
}

void test_without_home_wifi_saved_the_access_point_will_do() {
    Health h = healthy();
    h.homeWifiSet = false;
    h.homeWifiJoined = false;
    h.accessPoint = true;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(Fault::None), static_cast<uint8_t>(firstFault(h)));
    h.accessPoint = false;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(Fault::NoAccessPoint), static_cast<uint8_t>(firstFault(h)));
}

void test_the_web_server_and_the_loop_are_needed() {
    Health h = healthy();
    h.webServer = false;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(Fault::NoWebServer), static_cast<uint8_t>(firstFault(h)));
    h = healthy();
    h.loopRunning = false;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(Fault::LoopStalled), static_cast<uint8_t>(firstFault(h)));
}

void test_the_first_fault_is_named() {
    Health h; // nothing up at all
    h.homeWifiSet = true;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(Fault::NoHomeWifi), static_cast<uint8_t>(firstFault(h)));
    h.homeWifiJoined = true;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(Fault::NoWebServer), static_cast<uint8_t>(firstFault(h)));
    h.benchBuild = true;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(Fault::BenchBuild), static_cast<uint8_t>(firstFault(h)));
}

// An update running is no fault: the controller update over J1 at start runs alongside the check.
void test_an_update_running_is_no_fault() {
    Health h = healthy();
    h.updateRunning = true;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(Fault::None), static_cast<uint8_t>(firstFault(h)));
}

// The values are kept in the preferences, so a later build must read an older build's record the same way.
void test_the_kept_values_do_not_change() {
    TEST_ASSERT_EQUAL_UINT8(0, static_cast<uint8_t>(Fault::None));
    TEST_ASSERT_EQUAL_UINT8(1, static_cast<uint8_t>(Fault::BenchBuild));
    TEST_ASSERT_EQUAL_UINT8(2, static_cast<uint8_t>(Fault::NoHomeWifi));
    TEST_ASSERT_EQUAL_UINT8(3, static_cast<uint8_t>(Fault::NoAccessPoint));
    TEST_ASSERT_EQUAL_UINT8(4, static_cast<uint8_t>(Fault::NoWebServer));
    TEST_ASSERT_EQUAL_UINT8(5, static_cast<uint8_t>(Fault::LoopStalled));
    TEST_ASSERT_EQUAL_UINT8(0, static_cast<uint8_t>(Outcome::OnTrial));
    TEST_ASSERT_EQUAL_UINT8(1, static_cast<uint8_t>(Outcome::Kept));
    TEST_ASSERT_EQUAL_UINT8(2, static_cast<uint8_t>(Outcome::RolledBack));
}

void test_every_fault_has_its_text() {
    TEST_ASSERT_EQUAL_STRING("healthy", faultText(Fault::None));
    TEST_ASSERT_EQUAL_STRING("a bench build that never passes", faultText(Fault::BenchBuild));
    TEST_ASSERT_EQUAL_STRING("not on the home Wi-Fi", faultText(Fault::NoHomeWifi));
    TEST_ASSERT_EQUAL_STRING("no access point", faultText(Fault::NoAccessPoint));
    TEST_ASSERT_EQUAL_STRING("the web server has not started", faultText(Fault::NoWebServer));
    TEST_ASSERT_EQUAL_STRING("the main loop has stalled", faultText(Fault::LoopStalled));
    TEST_ASSERT_EQUAL_STRING("unknown", faultText(static_cast<Fault>(99))); // a record from a newer build
}

// --- kept or rolled back -----------------------------------------------------------------------------------------------

void test_a_healthy_image_is_kept_after_its_first_minute() {
    assertDecision(Verdict::Wait, Fault::None, decide(1000, healthy()));
    assertDecision(Verdict::Wait, Fault::None, decide(MIN_UPTIME_MS - 1, healthy()));
    assertDecision(Verdict::Keep, Fault::None, decide(MIN_UPTIME_MS, healthy()));
}

void test_a_healthy_image_is_kept_while_an_update_runs() {
    Health h = healthy();
    h.updateRunning = true;
    assertDecision(Verdict::Keep, Fault::None, decide(MIN_UPTIME_MS, h));
}

void test_an_image_healthy_only_later_is_kept_then() {
    Health h = healthy();
    h.homeWifiJoined = false;
    assertDecision(Verdict::Wait, Fault::NoHomeWifi, decide(MIN_UPTIME_MS, h));
    assertDecision(Verdict::Wait, Fault::NoHomeWifi, decide(DEADLINE_MS - 1, h));
    assertDecision(Verdict::Keep, Fault::None, decide(DEADLINE_MS - 1, healthy()));
}

void test_an_image_not_healthy_by_the_deadline_is_rolled_back() {
    Health h = healthy();
    h.webServer = false;
    assertDecision(Verdict::Wait, Fault::NoWebServer, decide(DEADLINE_MS - 1, h));
    assertDecision(Verdict::RollBack, Fault::NoWebServer, decide(DEADLINE_MS, h));
    assertDecision(Verdict::RollBack, Fault::NoWebServer, decide(DEADLINE_MS + 60000, h));
}

// Missing the home Wi-Fi at the start puts the module on its own access point until its next start; the image still waits
// for the deadline rather than going back at once, so that a later reconnect would count.
void test_missing_the_home_wifi_waits_for_the_deadline() {
    Health h = healthy();
    h.homeWifiJoined = false;
    h.accessPoint = true;
    assertDecision(Verdict::Wait, Fault::NoHomeWifi, decide(15000, h));
    assertDecision(Verdict::RollBack, Fault::NoHomeWifi, decide(DEADLINE_MS, h));
}

void test_an_update_running_at_the_deadline_finishes_first() {
    Health h = healthy();
    h.homeWifiJoined = false;
    h.updateRunning = true;
    assertDecision(Verdict::Wait, Fault::NoHomeWifi, decide(DEADLINE_MS, h));
    assertDecision(Verdict::Wait, Fault::NoHomeWifi, decide(DEADLINE_MS + UPDATE_GRACE_MS - 1, h));
    // ... but not for ever.
    assertDecision(Verdict::RollBack, Fault::NoHomeWifi, decide(DEADLINE_MS + UPDATE_GRACE_MS, h));
    // Once it has ended, the rollback comes at once.
    h.updateRunning = false;
    assertDecision(Verdict::RollBack, Fault::NoHomeWifi, decide(DEADLINE_MS + 1000, h));
}

void test_a_stalled_loop_holds_the_keep_off() {
    Health h = healthy();
    h.loopRunning = false;
    assertDecision(Verdict::Wait, Fault::LoopStalled, decide(MIN_UPTIME_MS, h));
    assertDecision(Verdict::RollBack, Fault::LoopStalled, decide(DEADLINE_MS, h));
}

void test_a_bench_build_is_never_kept() {
    Health h = healthy();
    h.benchBuild = true;
    assertDecision(Verdict::Wait, Fault::BenchBuild, decide(MIN_UPTIME_MS, h));
    assertDecision(Verdict::RollBack, Fault::BenchBuild, decide(DEADLINE_MS, h));
}

// --- the report of a rolled-back image ---------------------------------------------------------------------------------

void test_invalid_and_aborted_images_were_rolled_back() {
    TEST_ASSERT_TRUE(rolledBack(gm::MODULE_IMAGE_INVALID));
    TEST_ASSERT_TRUE(rolledBack(gm::MODULE_IMAGE_ABORTED));
    TEST_ASSERT_FALSE(rolledBack(gm::MODULE_IMAGE_VALID));
    TEST_ASSERT_FALSE(rolledBack(gm::MODULE_IMAGE_UNDEFINED));
    TEST_ASSERT_FALSE(rolledBack(gm::MODULE_IMAGE_NEW));
    TEST_ASSERT_FALSE(rolledBack(gm::MODULE_IMAGE_PENDING_VERIFY));
}

void test_the_report_of_a_failed_check() {
    char line[200];
    const int n = formatRolledBack(line, sizeof(line), "app1", true, "v1.10.0-g1234567", Outcome::RolledBack, Fault::NoHomeWifi);
    TEST_ASSERT_EQUAL_STRING("slot app1 holds v1.10.0-g1234567, rolled back: its check failed (not on the home Wi-Fi)", line);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(strlen(line)), n);
}

void test_the_report_of_a_restart_during_the_trial() {
    char line[200];
    TEST_ASSERT_TRUE(formatRolledBack(line, sizeof(line), "app0", true, "v1.10.0-g1234567", Outcome::OnTrial, Fault::None) > 0);
    TEST_ASSERT_EQUAL_STRING(
        "slot app0 holds v1.10.0-g1234567, rolled back: restarted during its trial (crash, watchdog, power cut or restart)",
        line);
}

void test_the_report_without_a_record_of_the_trial() {
    char line[200];
    TEST_ASSERT_TRUE(formatRolledBack(line, sizeof(line), "app1", false, "", Outcome::OnTrial, Fault::None) > 0);
    TEST_ASSERT_EQUAL_STRING("slot app1 holds an image that was rolled back; no record of its trial", line);
    // A record that says the image was kept cannot be the rolled-back image's.
    TEST_ASSERT_TRUE(formatRolledBack(line, sizeof(line), "app1", true, "v1.10.0-g1234567", Outcome::Kept, Fault::None) > 0);
    TEST_ASSERT_EQUAL_STRING("slot app1 holds an image that was rolled back; no record of its trial", line);
}

void test_a_report_that_does_not_fit_is_refused() {
    char line[20];
    TEST_ASSERT_TRUE(formatRolledBack(line, sizeof(line), "app1", false, "", Outcome::OnTrial, Fault::None) < 0);
    TEST_ASSERT_TRUE(formatRolledBack(nullptr, 10, "app1", false, "", Outcome::OnTrial, Fault::None) < 0);
    TEST_ASSERT_TRUE(formatRolledBack(line, 0, "app1", false, "", Outcome::OnTrial, Fault::None) < 0);
}

void test_the_elf_sha_prefix_is_lowercase_hex() {
    const uint8_t sha[32] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF, 0xFF};
    char out[17];
    TEST_ASSERT_TRUE(elfShaPrefix(out, sizeof(out), sha, 8));
    TEST_ASSERT_EQUAL_STRING("0123456789abcdef", out);
    TEST_ASSERT_FALSE(elfShaPrefix(out, 16, sha, 8)); // no room for the NUL
    TEST_ASSERT_FALSE(elfShaPrefix(nullptr, 17, sha, 8));
    TEST_ASSERT_FALSE(elfShaPrefix(out, sizeof(out), nullptr, 8));
}

} // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_an_image_pending_verify_runs_on_trial);
    RUN_TEST(test_an_image_pending_verify_with_nothing_to_go_back_to_is_kept_at_once);
    RUN_TEST(test_an_image_still_new_shows_a_bootloader_without_rollback);
    RUN_TEST(test_a_kept_or_usb_written_image_is_not_on_trial);
    RUN_TEST(test_an_unknown_or_unreadable_state_is_left_alone);
    RUN_TEST(test_a_good_image_has_no_fault);
    RUN_TEST(test_with_home_wifi_saved_the_station_must_be_joined);
    RUN_TEST(test_without_home_wifi_saved_the_access_point_will_do);
    RUN_TEST(test_the_web_server_and_the_loop_are_needed);
    RUN_TEST(test_the_first_fault_is_named);
    RUN_TEST(test_an_update_running_is_no_fault);
    RUN_TEST(test_the_kept_values_do_not_change);
    RUN_TEST(test_every_fault_has_its_text);
    RUN_TEST(test_a_healthy_image_is_kept_after_its_first_minute);
    RUN_TEST(test_a_healthy_image_is_kept_while_an_update_runs);
    RUN_TEST(test_an_image_healthy_only_later_is_kept_then);
    RUN_TEST(test_an_image_not_healthy_by_the_deadline_is_rolled_back);
    RUN_TEST(test_missing_the_home_wifi_waits_for_the_deadline);
    RUN_TEST(test_an_update_running_at_the_deadline_finishes_first);
    RUN_TEST(test_a_stalled_loop_holds_the_keep_off);
    RUN_TEST(test_a_bench_build_is_never_kept);
    RUN_TEST(test_invalid_and_aborted_images_were_rolled_back);
    RUN_TEST(test_the_report_of_a_failed_check);
    RUN_TEST(test_the_report_of_a_restart_during_the_trial);
    RUN_TEST(test_the_report_without_a_record_of_the_trial);
    RUN_TEST(test_a_report_that_does_not_fit_is_refused);
    RUN_TEST(test_the_elf_sha_prefix_is_lowercase_hex);
    return UNITY_END();
}
