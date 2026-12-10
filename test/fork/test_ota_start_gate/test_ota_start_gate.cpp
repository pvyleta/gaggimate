// Pins when the web UI's Update may start (src/display/core/OtaStartGate.h, T-55): never over another update, a running
// process or an autotune, and only with an offer.

#include <string.h>
#include <unity.h>

#include "display/core/OtaStartGate.h"

using namespace ota_start_gate;

void setUp() {}
void tearDown() {}

void test_an_idle_machine_with_an_offer_may_update() { TEST_ASSERT_TRUE(refusal(false, false, false, true) == Refusal::None); }

void test_each_reason_alone_refuses() {
    TEST_ASSERT_TRUE(refusal(true, false, false, true) == Refusal::Updating);
    TEST_ASSERT_TRUE(refusal(false, true, false, true) == Refusal::ProcessActive);
    TEST_ASSERT_TRUE(refusal(false, false, true, true) == Refusal::Autotuning);
    TEST_ASSERT_TRUE(refusal(false, false, false, false) == Refusal::NothingOffered);
}

void test_only_an_idle_machine_with_an_offer_may_update() {
    for (int bits = 0; bits < 16; bits++) {
        const bool otherUpdate = (bits & 1) != 0;
        const bool processActive = (bits & 2) != 0;
        const bool autotuning = (bits & 4) != 0;
        const bool updateOffered = (bits & 8) != 0;
        const bool allowed = !otherUpdate && !processActive && !autotuning && updateOffered;
        TEST_ASSERT_EQUAL_MESSAGE(allowed, refusal(otherUpdate, processActive, autotuning, updateOffered) == Refusal::None,
                                  "allowed");
    }
}

// Another update holds the module, so nothing else matters; a process outranks the autotune; what the machine is doing
// outranks the offer, so that the process gate can be seen on the machine with nothing offered.
void test_the_first_reason_that_holds_is_given() {
    TEST_ASSERT_TRUE(refusal(true, true, true, false) == Refusal::Updating);
    TEST_ASSERT_TRUE(refusal(true, false, false, false) == Refusal::Updating);
    TEST_ASSERT_TRUE(refusal(false, true, true, false) == Refusal::ProcessActive);
    TEST_ASSERT_TRUE(refusal(false, true, false, false) == Refusal::ProcessActive);
    TEST_ASSERT_TRUE(refusal(false, false, true, false) == Refusal::Autotuning);
}

// What GitHubOTA::update() installs: the controller only when asked for and offered, the module the same.
void test_an_offer_counts_only_for_the_parts_asked_for() {
    TEST_ASSERT_TRUE(offered(true, true, true, true));
    TEST_ASSERT_TRUE(offered(true, true, false, false));  // "controller", and a controller build is offered
    TEST_ASSERT_TRUE(offered(false, false, true, true));  // "display", and a module build is offered
    TEST_ASSERT_TRUE(offered(true, false, true, true));   // both asked, only the module's offered
    TEST_ASSERT_FALSE(offered(false, true, true, false)); // "display", but only a controller build is offered
    TEST_ASSERT_FALSE(offered(true, false, false, true)); // "controller", but only a module build is offered
    TEST_ASSERT_FALSE(offered(true, false, true, false)); // both asked, nothing offered
    TEST_ASSERT_FALSE(offered(false, true, false, true)); // nothing asked (controller updates off, "controller")
}

void test_every_refusal_has_its_own_text() {
    const char *texts[] = {reason(Refusal::Updating), reason(Refusal::NothingOffered), reason(Refusal::ProcessActive),
                           reason(Refusal::Autotuning)};
    const int count = sizeof(texts) / sizeof(texts[0]);
    for (int i = 0; i < count; i++) {
        TEST_ASSERT_TRUE(strlen(texts[i]) > 0);
        for (int j = i + 1; j < count; j++) {
            TEST_ASSERT_TRUE(strcmp(texts[i], texts[j]) != 0);
        }
    }
    TEST_ASSERT_EQUAL_STRING("", reason(Refusal::None));
}

// The texts are what the web UI and fork/scripts/bench/gm.py show; a change here is a change they see.
void test_the_texts_name_what_runs() {
    TEST_ASSERT_EQUAL_STRING("another update is under way", reason(Refusal::Updating));
    TEST_ASSERT_EQUAL_STRING("no update is offered", reason(Refusal::NothingOffered));
    TEST_ASSERT_EQUAL_STRING("a shot, steam, hot water or grind is running", reason(Refusal::ProcessActive));
    TEST_ASSERT_EQUAL_STRING("the PID autotune is running", reason(Refusal::Autotuning));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_an_idle_machine_with_an_offer_may_update);
    RUN_TEST(test_each_reason_alone_refuses);
    RUN_TEST(test_only_an_idle_machine_with_an_offer_may_update);
    RUN_TEST(test_the_first_reason_that_holds_is_given);
    RUN_TEST(test_an_offer_counts_only_for_the_parts_asked_for);
    RUN_TEST(test_every_refusal_has_its_own_text);
    RUN_TEST(test_the_texts_name_what_runs);
    return UNITY_END();
}
