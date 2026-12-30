// Pins steam_refill: the steam pump's pressure limit is the saturation pressure a margin below the shown boiler temperature,
// the margin is the Temperature Offset plus 2 C, and the limit is never less than the Steam Pump Cutoff setting
// (fork/display/SteamRefill.h).
#include <unity.h>

#include <cmath>

#include <SteamRefill.h>

using namespace steam_refill;

void setUp() {}
void tearDown() {}

namespace {

void test_saturation_matches_the_steam_tables() {
    // Steam tables, absolute bar less 1.013: 120 C 1.985, 134 C 3.041, 145 C 4.155, 155 C 5.433, 170 C 7.917
    TEST_ASSERT_FLOAT_WITHIN(0.03f, 0.972f, saturationBar(120.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.03f, 2.028f, saturationBar(134.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.04f, 3.142f, saturationBar(145.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 4.420f, saturationBar(155.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.07f, 6.904f, saturationBar(170.0f));
}

void test_no_pressure_at_or_below_boiling() {
    TEST_ASSERT_EQUAL_FLOAT(0.0f, saturationBar(100.0f));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, saturationBar(20.0f));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, saturationBar(-300.0f));
}

void test_the_margin_is_the_offset_plus_the_base() {
    TEST_ASSERT_EQUAL_FLOAT(10.0f, marginC(8.0f));
    TEST_ASSERT_EQUAL_FLOAT(BASE_MARGIN_C, marginC(0.0f));
    TEST_ASSERT_EQUAL_FLOAT(BASE_MARGIN_C, marginC(-5.0f)); // a negative offset counts as none
    TEST_ASSERT_EQUAL_FLOAT(BASE_MARGIN_C, marginC(NAN));
}

void test_the_limit_follows_the_boiler_at_steam_temperature() {
    // 155 C shown, offset 8: the pump runs below the saturation pressure at 145 C, not below 2 bar
    TEST_ASSERT_FLOAT_WITHIN(0.001f, saturationBar(145.0f), pumpLimit(155.0f, 2.0f, 8.0f));
    TEST_ASSERT_TRUE(pumpLimit(155.0f, 2.0f, 8.0f) > 3.0f);
    // with the wand shut the water is within the margin of the shown temperature, so the boiler rests above the limit
    TEST_ASSERT_TRUE(pumpLimit(155.0f, 2.0f, 8.0f) < saturationBar(150.0f));
    // a boiler that has cooled while steaming asks for less
    TEST_ASSERT_TRUE(pumpLimit(148.0f, 2.0f, 8.0f) < pumpLimit(155.0f, 2.0f, 8.0f));
}

void test_a_smaller_offset_leaves_less_room() {
    TEST_ASSERT_FLOAT_WITHIN(0.001f, saturationBar(153.0f), pumpLimit(155.0f, 2.0f, 0.0f));
    TEST_ASSERT_TRUE(pumpLimit(155.0f, 2.0f, 0.0f) > pumpLimit(155.0f, 2.0f, 4.0f));
    TEST_ASSERT_TRUE(pumpLimit(155.0f, 2.0f, 4.0f) > pumpLimit(155.0f, 2.0f, 8.0f));
}

void test_the_setting_is_the_least_limit() {
    TEST_ASSERT_EQUAL_FLOAT(2.0f, pumpLimit(140.0f, 2.0f, 8.0f)); // saturation at 130 C is 1.7 bar
    TEST_ASSERT_EQUAL_FLOAT(2.0f, pumpLimit(93.0f, 2.0f, 8.0f));
    TEST_ASSERT_EQUAL_FLOAT(4.0f, pumpLimit(155.0f, 4.0f, 8.0f));
}

void test_no_limit_stays_no_limit() {
    TEST_ASSERT_EQUAL_FLOAT(0.0f, pumpLimit(155.0f, 0.0f, 8.0f));
    TEST_ASSERT_EQUAL_FLOAT(-1.0f, pumpLimit(155.0f, -1.0f, 8.0f));
}

void test_a_wild_reading_cannot_raise_the_limit_past_its_top() {
    TEST_ASSERT_EQUAL_FLOAT(MAX_LIMIT_BAR, pumpLimit(400.0f, 2.0f, 8.0f));
    TEST_ASSERT_EQUAL_FLOAT(MAX_LIMIT_BAR, pumpLimit(170.0f, 2.0f, 0.0f));
    TEST_ASSERT_EQUAL_FLOAT(2.0f, pumpLimit(NAN, 2.0f, 8.0f));
    TEST_ASSERT_EQUAL_FLOAT(2.0f, pumpLimit(-INFINITY, 2.0f, 8.0f));
    TEST_ASSERT_EQUAL_FLOAT(MAX_LIMIT_BAR, pumpLimit(INFINITY, 2.0f, 8.0f));
}

} // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_saturation_matches_the_steam_tables);
    RUN_TEST(test_no_pressure_at_or_below_boiling);
    RUN_TEST(test_the_margin_is_the_offset_plus_the_base);
    RUN_TEST(test_the_limit_follows_the_boiler_at_steam_temperature);
    RUN_TEST(test_a_smaller_offset_leaves_less_room);
    RUN_TEST(test_the_setting_is_the_least_limit);
    RUN_TEST(test_no_limit_stays_no_limit);
    RUN_TEST(test_a_wild_reading_cannot_raise_the_limit_past_its_top);
    return UNITY_END();
}
