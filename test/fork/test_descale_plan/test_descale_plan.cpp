// Pins the drinks UI's descale plan (fork/display/DescalePlan.h).
#include <unity.h>

#include <DescalePlan.h>

using namespace descale_plan;

void setUp() {}
void tearDown() {}

void test_a_two_litre_tank_keeps_its_reserve() {
    TEST_ASSERT_EQUAL_FLOAT(1700.0f, usableMl(2000));
    const std::vector<float> p = portions(2000);
    TEST_ASSERT_EQUAL(6, p.size());
    float sum = 0.0f;
    for (float ml : p)
        sum += ml;
    TEST_ASSERT_EQUAL_FLOAT(1700.0f, sum);
    TEST_ASSERT_EQUAL_FLOAT(200.0f, p.back());
}

void test_a_small_rest_joins_the_last_portion() {
    // 1260 ml usable from 1490: 300 x 3 and 360, never a 60 ml portion of its own
    const std::vector<float> p = portions(1490);
    TEST_ASSERT_EQUAL(4, p.size());
    TEST_ASSERT_EQUAL_FLOAT(360.0f, p.back());
}

void test_soaks_come_between_portions_only() {
    const std::vector<Step> s = descaleSteps(2000);
    TEST_ASSERT_EQUAL(11, s.size());
    TEST_ASSERT_TRUE(s.front().kind == Kind::Portion);
    TEST_ASSERT_TRUE(s.back().kind == Kind::Portion);
    for (size_t i = 0; i < s.size(); i++)
        TEST_ASSERT_TRUE(s[i].kind == (i % 2 == 0 ? Kind::Portion : Kind::Soak));
    TEST_ASSERT_EQUAL(5, s[1].of);
    TEST_ASSERT_EQUAL(6, s.back().number);
}

void test_every_step_stays_under_the_phase_limit() {
    for (int tank : {kMinTankMl, 1490, 2000, kMaxTankMl})
        for (const Step &s : descaleSteps(tank))
            TEST_ASSERT_TRUE(s.seconds < 300.0f);
}

// The pump is rated for 2 minutes on, 1 minute off.
void test_the_pump_rests_in_both_programs() {
    for (int tank : {kMinTankMl, 1490, 2000, kMaxTankMl}) {
        for (const std::vector<Step> &s : {descaleSteps(tank), rinseSteps(tank)}) {
            TEST_ASSERT_EQUAL(2 * portions(tank).size() - 1, s.size());
            for (size_t i = 0; i < s.size(); i++) {
                TEST_ASSERT_TRUE(s[i].kind == (i % 2 == 0 ? Kind::Portion : Kind::Soak));
                if (s[i].kind == Kind::Portion)
                    TEST_ASSERT_TRUE(s[i].seconds <= 120.0f);
                else
                    TEST_ASSERT_TRUE(s[i].seconds >= s[i - 1].seconds / 2.0f);
            }
        }
    }
    TEST_ASSERT_EQUAL_FLOAT(30.0f, rinseSteps(2000)[1].seconds);
}

void test_tank_sizes_outside_the_range_are_clamped() {
    TEST_ASSERT_EQUAL_FLOAT(usableMl(kMinTankMl), usableMl(0));
    TEST_ASSERT_EQUAL_FLOAT(usableMl(kMaxTankMl), usableMl(100000));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_a_two_litre_tank_keeps_its_reserve);
    RUN_TEST(test_a_small_rest_joins_the_last_portion);
    RUN_TEST(test_soaks_come_between_portions_only);
    RUN_TEST(test_every_step_stays_under_the_phase_limit);
    RUN_TEST(test_the_pump_rests_in_both_programs);
    RUN_TEST(test_tank_sizes_outside_the_range_are_clamped);
    return UNITY_END();
}
