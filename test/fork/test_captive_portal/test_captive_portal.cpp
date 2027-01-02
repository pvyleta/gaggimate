// Pins which host names are redirected to the web UI while the access point is open (src/display/util/CaptivePortal.h).
#include <unity.h>

#include "../../../src/display/util/CaptivePortal.h"

void setUp() {}
void tearDown() {}

namespace {

using captive_portal::isForeignHost;

void test_the_hosts_of_connectivity_checks_are_foreign() {
    TEST_ASSERT_TRUE(isForeignHost("conn-service-eu-04.allawnos.com")); // OnePlus
    TEST_ASSERT_TRUE(isForeignHost("connectivitycheck.gstatic.com:80"));
    TEST_ASSERT_TRUE(isForeignHost("a.io"));
    TEST_ASSERT_TRUE(isForeignHost("1.example.com"));
    TEST_ASSERT_TRUE(isForeignHost("gaggimate.local.example.com"));
    TEST_ASSERT_TRUE(isForeignHost("connectivitycheck.gstatic.com.:80"));
}

void test_the_display_answers_to_its_address_and_its_names() {
    TEST_ASSERT_FALSE(isForeignHost("4.4.4.1"));
    TEST_ASSERT_FALSE(isForeignHost("4.4.4.1:80"));
    TEST_ASSERT_FALSE(isForeignHost("[fe80::1]:80"));
    TEST_ASSERT_FALSE(isForeignHost("gaggimate.local"));
    TEST_ASSERT_FALSE(isForeignHost("GaggiMate.Local:80"));
    TEST_ASSERT_FALSE(isForeignHost("gaggimate.local."));
    TEST_ASSERT_FALSE(isForeignHost("gaggimate.local.:80"));
    TEST_ASSERT_FALSE(isForeignHost("gaggimate"));
    TEST_ASSERT_FALSE(isForeignHost("localhost:8080"));
}

void test_a_request_without_a_host_is_served() { TEST_ASSERT_FALSE(isForeignHost("")); }

} // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_the_hosts_of_connectivity_checks_are_foreign);
    RUN_TEST(test_the_display_answers_to_its_address_and_its_names);
    RUN_TEST(test_a_request_without_a_host_is_served);
    return UNITY_END();
}
