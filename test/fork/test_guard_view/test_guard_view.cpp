// Pins the status bar's words about the boiler (fork/display/GuardView.h): cooling with its time left when there is
// one, too hot to brew, and nothing otherwise. Cooling wins over too hot: it is what the machine does now.
#include <unity.h>

#include <GuardView.h>

using guard_view::GuardView;

void setUp() {}
void tearDown() {}

namespace {

const char *text(const GuardView &v) {
    static char buf[24];
    return guard_view::statusText(v, buf, sizeof(buf));
}

void test_cooling_shows_its_time_left() {
    GuardView v;
    v.tooHot = true;
    v.cooling = GuardView::Cooling::Running;
    v.coolingSecondsLeft = 75;
    TEST_ASSERT_EQUAL_STRING("Cooling 1:15", text(v));
    v.coolingSecondsLeft = -1;
    TEST_ASSERT_EQUAL_STRING("Cooling", text(v));
}

void test_too_hot_says_so() {
    GuardView v;
    v.tooHot = true;
    v.cooling = GuardView::Cooling::Possible;
    TEST_ASSERT_EQUAL_STRING("Too hot to brew", text(v));
}

void test_nothing_otherwise() {
    GuardView v;
    v.offTarget = true; // the question asks; the bar stays quiet
    TEST_ASSERT_NULL(text(v));
}

void test_off_the_target_says_where_the_boiler_goes() {
    char buf[32];
    GuardView v;
    v.temp = 86.7f;
    v.target = 93.0f;
    TEST_ASSERT_NULL(guard_view::offTargetText(v, buf, sizeof(buf))); // near enough for a shot
    v.nearTarget = false;
    TEST_ASSERT_EQUAL_STRING("Heating to 93\xC2\xB0", guard_view::offTargetText(v, buf, sizeof(buf)));
    v.temp = 93.0f;
    v.target = 86.5f;
    TEST_ASSERT_EQUAL_STRING("Cooling to 87\xC2\xB0", guard_view::offTargetText(v, buf, sizeof(buf))); // as the question rounds
    v.temp = 0.0f;                                                                                     // no reading
    TEST_ASSERT_NULL(guard_view::offTargetText(v, buf, sizeof(buf)));
}

// Without GM_BREW_GUARD the view is the default one: nothing held, nothing to say.
struct NoController {};
void test_without_the_check_nothing_is_held() {
    NoController c;
    const GuardView v = guard_view::guardView(&c);
    TEST_ASSERT_FALSE(v.tooHot);
    TEST_ASSERT_FALSE(v.offTarget);
    TEST_ASSERT_TRUE(v.cooling == GuardView::Cooling::NotOffered);
    TEST_ASSERT_NULL(text(v));
}

} // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_cooling_shows_its_time_left);
    RUN_TEST(test_too_hot_says_so);
    RUN_TEST(test_nothing_otherwise);
    RUN_TEST(test_off_the_target_says_where_the_boiler_goes);
    RUN_TEST(test_without_the_check_nothing_is_held);
    return UNITY_END();
}
