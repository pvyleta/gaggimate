// Fork (pvyleta/gaggimate), T-55: when the web UI's Update may start (src/display/core/OtaStartGate.h).

#include <string.h>
#include <unity.h>

#include "display/core/OtaStartGate.h"

using namespace ota_start_gate;

void setUp() {}
void tearDown() {}

void test_an_idle_machine_may_update() { TEST_ASSERT_TRUE(refusal(false, false, false) == Refusal::None); }

void test_each_reason_alone_refuses() {
    TEST_ASSERT_TRUE(refusal(true, false, false) == Refusal::Updating);
    TEST_ASSERT_TRUE(refusal(false, true, false) == Refusal::ProcessActive);
    TEST_ASSERT_TRUE(refusal(false, false, true) == Refusal::Autotuning);
}

void test_only_an_idle_machine_may_update() {
    for (int bits = 1; bits < 8; bits++) {
        const bool otherUpdate = (bits & 1) != 0;
        const bool processActive = (bits & 2) != 0;
        const bool autotuning = (bits & 4) != 0;
        TEST_ASSERT_TRUE_MESSAGE(refusal(otherUpdate, processActive, autotuning) != Refusal::None, "refused");
    }
}

// Another update holds the module, so nothing else about the machine matters; a process outranks the autotune.
void test_the_first_reason_that_holds_is_given() {
    TEST_ASSERT_TRUE(refusal(true, true, true) == Refusal::Updating);
    TEST_ASSERT_TRUE(refusal(true, true, false) == Refusal::Updating);
    TEST_ASSERT_TRUE(refusal(true, false, true) == Refusal::Updating);
    TEST_ASSERT_TRUE(refusal(false, true, true) == Refusal::ProcessActive);
}

void test_every_refusal_has_its_own_text() {
    const char *updating = reason(Refusal::Updating);
    const char *process = reason(Refusal::ProcessActive);
    const char *autotune = reason(Refusal::Autotuning);
    TEST_ASSERT_TRUE(strlen(updating) > 0);
    TEST_ASSERT_TRUE(strlen(process) > 0);
    TEST_ASSERT_TRUE(strlen(autotune) > 0);
    TEST_ASSERT_TRUE(strcmp(updating, process) != 0);
    TEST_ASSERT_TRUE(strcmp(updating, autotune) != 0);
    TEST_ASSERT_TRUE(strcmp(process, autotune) != 0);
    TEST_ASSERT_EQUAL_STRING("", reason(Refusal::None));
}

// The texts are what the web UI and scripts/bench/gm.py show; a change here is a change they see.
void test_the_texts_name_what_runs() {
    TEST_ASSERT_EQUAL_STRING("another update is under way", reason(Refusal::Updating));
    TEST_ASSERT_EQUAL_STRING("a shot, steam, hot water or grind is running", reason(Refusal::ProcessActive));
    TEST_ASSERT_EQUAL_STRING("the PID autotune is running", reason(Refusal::Autotuning));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_an_idle_machine_may_update);
    RUN_TEST(test_each_reason_alone_refuses);
    RUN_TEST(test_only_an_idle_machine_may_update);
    RUN_TEST(test_the_first_reason_that_holds_is_given);
    RUN_TEST(test_every_refusal_has_its_own_text);
    RUN_TEST(test_the_texts_name_what_runs);
    return UNITY_END();
}
