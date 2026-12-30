// Which texts the settings page may store as the boiler's step response (src/display/util/BoilerStepText.h).
#include <unity.h>

#include <display/util/BoilerStepText.h>

void setUp() {}
void tearDown() {}

namespace {

void test_takes_what_an_autotune_stores() {
    TEST_ASSERT_TRUE(BoilerStepText::valid("8.000,4.740,1.4990"));
    TEST_ASSERT_TRUE(BoilerStepText::valid("8,4,1e0"));
    TEST_ASSERT_TRUE(BoilerStepText::valid("")); // no autotune yet
}

void test_refuses_anything_else() {
    for (const char *text : {"8.0,4.7", "8.0,4.7,1.5,2", "0,4.7,1.5", "8.0,-4.7,1.5", "8.0,4.7,nan", "8.0,inf,1.5", "x", " ",
                             "8.0;4.7;1.5", "8,4,1e", "8,4,1e+", "8,4,1.5,", "8,,1.5"}) {
        TEST_ASSERT_FALSE_MESSAGE(BoilerStepText::valid(text), text);
    }
    TEST_ASSERT_FALSE(BoilerStepText::valid(nullptr));
}

} // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_takes_what_an_autotune_stores);
    RUN_TEST(test_refuses_anything_else);
    return UNITY_END();
}
