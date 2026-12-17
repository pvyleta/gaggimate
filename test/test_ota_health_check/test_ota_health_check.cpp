// Unit tests: keep-or-roll-back decision for a display image booted after an OTA.
// Host-side, no ESP32/Arduino runtime — pio test -e native -f test_ota_health_check.

#include <unity.h>

#include "display/plugins/OtaHealthCheck.h"

using namespace ota_health;

static Health onHomeWifi() {
    Health h;
    h.homeWifiConfigured = true;
    h.homeWifiConnected = true;
    h.webServerStarted = true;
    h.loopRunning = true;
    return h;
}

static Health onAccessPoint() {
    Health h;
    h.accessPoint = true;
    h.webServerStarted = true;
    h.loopRunning = true;
    return h;
}

static void expect(Verdict verdict, Fault fault, Decision d) {
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(verdict), static_cast<int>(d.verdict), "verdict");
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(fault), static_cast<int>(d.fault), "fault");
}

void test_healthy_image_waits_for_min_uptime() {
    expect(Verdict::WAIT, Fault::NONE, decide(MIN_UPTIME_MS - 1, onHomeWifi()));
    expect(Verdict::KEEP, Fault::NONE, decide(MIN_UPTIME_MS, onHomeWifi()));
    expect(Verdict::KEEP, Fault::NONE, decide(MIN_UPTIME_MS, onAccessPoint()));
}

void test_unhealthy_image_waits_until_deadline() {
    Health h = onHomeWifi();
    h.homeWifiConnected = false;
    expect(Verdict::WAIT, Fault::NO_HOME_WIFI, decide(DEADLINE_MS - 1, h));
    expect(Verdict::ROLL_BACK, Fault::NO_HOME_WIFI, decide(DEADLINE_MS, h));
}

void test_image_that_recovers_before_deadline_is_kept() {
    Health h = onHomeWifi();
    h.homeWifiConnected = false;
    expect(Verdict::WAIT, Fault::NO_HOME_WIFI, decide(MIN_UPTIME_MS + 1000, h));
    h.homeWifiConnected = true;
    expect(Verdict::KEEP, Fault::NONE, decide(MIN_UPTIME_MS + 2000, h));
}

// An access point fallback does not count when home WiFi is configured: updates cannot be downloaded through it.
void test_access_point_does_not_replace_configured_home_wifi() {
    Health h = onHomeWifi();
    h.homeWifiConnected = false;
    h.accessPoint = true;
    expect(Verdict::ROLL_BACK, Fault::NO_HOME_WIFI, decide(DEADLINE_MS, h));
}

void test_each_fault_is_reported() {
    Health h = onAccessPoint();
    h.accessPoint = false;
    expect(Verdict::ROLL_BACK, Fault::NO_ACCESS_POINT, decide(DEADLINE_MS, h));

    h = onHomeWifi();
    h.webServerStarted = false;
    expect(Verdict::ROLL_BACK, Fault::NO_WEB_SERVER, decide(DEADLINE_MS, h));

    h = onHomeWifi();
    h.loopRunning = false;
    expect(Verdict::ROLL_BACK, Fault::LOOP_STALLED, decide(DEADLINE_MS, h));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_healthy_image_waits_for_min_uptime);
    RUN_TEST(test_unhealthy_image_waits_until_deadline);
    RUN_TEST(test_image_that_recovers_before_deadline_is_kept);
    RUN_TEST(test_access_point_does_not_replace_configured_home_wifi);
    RUN_TEST(test_each_fault_is_reported);
    return UNITY_END();
}
