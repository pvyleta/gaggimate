// Pins the heater-rise windows that machine profiles bring before an autotune (fork/display/ProfileBoilerStep.h): 35 s for
// the small fast boilers, longer than any window estimated for them, and none for the other profiles, which keep 45 s.
#include <initializer_list>
#include <unity.h>

#include <HeaterRiseGuard.h>
#include <ProfileBoilerStep.h>

void setUp() {}
void tearDown() {}

namespace {

uint32_t windowFor(const char *id) {
    ProfileBoilerStep::Step step{};
    if (!ProfileBoilerStep::forProfile(id, step))
        return heater_rise_guard::kDefaultWindowMs;
    return heater_rise_guard::windowMsFor(step.delayS, step.lagS, step.rateCPerS);
}

void test_small_fast_boilers_get_35_s() {
    for (const char *id : {"gaggia-classic", "gaggia-classic-pro", "delonghi-dedica"}) {
        TEST_ASSERT_UINT32_WITHIN_MESSAGE(500, 35000, windowFor(id), id);
    }
}

void test_longer_than_the_measured_classic() {
    // The owner's Gaggia Classic, from its autotune: 9 s dead time, 4.6 s lag, 1.48 C/s.
    const uint32_t measured = heater_rise_guard::windowMsFor(9.0f, 4.6f, 1.48f);
    TEST_ASSERT_UINT32_WITHIN(100, 20900, measured);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(measured * 3 / 2, windowFor("gaggia-classic"));
}

void test_other_profiles_keep_the_default() {
    for (const char *id : {"rancilio-silvia", "delonghi-ecp", "spx", "spx-220v", "max-default", "profitec-move-220v", "", "x"}) {
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(heater_rise_guard::kDefaultWindowMs, windowFor(id), id);
    }
    TEST_ASSERT_EQUAL_UINT32(heater_rise_guard::kDefaultWindowMs, windowFor(nullptr));
}

} // namespace

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_small_fast_boilers_get_35_s);
    RUN_TEST(test_longer_than_the_measured_classic);
    RUN_TEST(test_other_profiles_keep_the_default);
    return UNITY_END();
}
