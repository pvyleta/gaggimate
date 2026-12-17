// When a web request may start an update: pio test -e native -f test_ota_start_gate.

#include <unity.h>

#include "display/core/OtaStartGate.h"

void setUp() {}
void tearDown() {}

void test_an_offered_update_on_an_idle_machine_starts() {
    TEST_ASSERT_TRUE(otaStartRefusal(false, false, false, true) == OtaRefusal::None);
}

void test_each_state_refuses_on_its_own() {
    TEST_ASSERT_TRUE(otaStartRefusal(true, false, false, true) == OtaRefusal::Updating);
    TEST_ASSERT_TRUE(otaStartRefusal(false, true, false, true) == OtaRefusal::ProcessActive);
    TEST_ASSERT_TRUE(otaStartRefusal(false, false, true, true) == OtaRefusal::Autotuning);
    TEST_ASSERT_TRUE(otaStartRefusal(false, false, false, false) == OtaRefusal::NothingOffered);
}

void test_the_machine_state_is_reported_before_the_missing_offer() {
    TEST_ASSERT_TRUE(otaStartRefusal(true, true, true, false) == OtaRefusal::Updating);
    TEST_ASSERT_TRUE(otaStartRefusal(false, true, true, false) == OtaRefusal::ProcessActive);
    TEST_ASSERT_TRUE(otaStartRefusal(false, false, true, false) == OtaRefusal::Autotuning);
}

// The web UI's System tab matches these keys.
void test_reasons_are_the_keys_the_web_ui_knows() {
    TEST_ASSERT_EQUAL_STRING("updating", otaRefusalReason(OtaRefusal::Updating));
    TEST_ASSERT_EQUAL_STRING("process", otaRefusalReason(OtaRefusal::ProcessActive));
    TEST_ASSERT_EQUAL_STRING("autotune", otaRefusalReason(OtaRefusal::Autotuning));
    TEST_ASSERT_EQUAL_STRING("nothing", otaRefusalReason(OtaRefusal::NothingOffered));
    TEST_ASSERT_EQUAL_STRING("", otaRefusalReason(OtaRefusal::None));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_an_offered_update_on_an_idle_machine_starts);
    RUN_TEST(test_each_state_refuses_on_its_own);
    RUN_TEST(test_the_machine_state_is_reported_before_the_missing_offer);
    RUN_TEST(test_reasons_are_the_keys_the_web_ui_knows);
    return UNITY_END();
}
