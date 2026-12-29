// Pins what a drink does after its shot (fork/display/AfterShot.h).
#include <unity.h>

#include <AfterShot.h>

using namespace after_shot;

void setUp() {}
void tearDown() {}

static drinks::Drink drink(drinks::AfterShot after, uint8_t timeoutMin = 5) {
    drinks::Drink d;
    d.id = "d1";
    d.name = "Cappuccino";
    d.after = after;
    d.steamTimeoutMin = timeoutMin;
    return d;
}

void test_steam_then_back_to_brew_after_the_timeout() {
    Planner p;
    const auto d = drink(drinks::AfterShot::Steam, 2);
    p.onShotStart(&d);
    TEST_ASSERT_EQUAL(Action::Steam, static_cast<int>(p.onShotEnd(false, 27000, 1000, true)));
    TEST_ASSERT_TRUE(p.steaming());
    TEST_ASSERT_EQUAL_UINT32(120000, p.steamLeftMs(1000));
    TEST_ASSERT_EQUAL(Action::None, static_cast<int>(p.tick(1000 + 119999, true)));
    TEST_ASSERT_EQUAL(Action::BackToBrew, static_cast<int>(p.tick(1000 + 120000, true)));
    TEST_ASSERT_FALSE(p.steaming());
    TEST_ASSERT_EQUAL(Action::None, static_cast<int>(p.tick(1000 + 200000, true)));
}

void test_leaving_steam_by_hand_cancels_the_return() {
    Planner p;
    const auto d = drink(drinks::AfterShot::Steam, 1);
    p.onShotStart(&d);
    p.onShotEnd(false, 27000, 0, true);
    TEST_ASSERT_EQUAL(Action::None, static_cast<int>(p.tick(10000, false)));
    TEST_ASSERT_FALSE(p.steaming());
    TEST_ASSERT_EQUAL(Action::None, static_cast<int>(p.tick(70000, true)));
}

void test_a_shot_stopped_by_hand_only_offers_steam() {
    Planner p;
    const auto d = drink(drinks::AfterShot::Steam, 3);
    p.onShotStart(&d);
    TEST_ASSERT_EQUAL(Action::OfferSteam, static_cast<int>(p.onShotEnd(false, 27000, 0, false)));
    TEST_ASSERT_FALSE(p.steaming());
    TEST_ASSERT_TRUE(p.steamOffered());
    TEST_ASSERT_TRUE(p.takeOfferedSteam(5000)); // the Steam button: the drink's timeout runs from here
    TEST_ASSERT_FALSE(p.steamOffered());
    TEST_ASSERT_EQUAL_UINT32(180000, p.steamLeftMs(5000));
    TEST_ASSERT_EQUAL(Action::BackToBrew, static_cast<int>(p.tick(5000 + 180000, true)));
    TEST_ASSERT_FALSE(p.takeOfferedSteam(200000));

    p.onShotStart(&d); // the next shot withdraws an offer not taken
    p.onShotEnd(false, 27000, 0, false);
    p.onShotStart(&d);
    TEST_ASSERT_FALSE(p.steamOffered());
}

void test_a_drink_without_steam_does_nothing() {
    Planner p;
    const auto d = drink(drinks::AfterShot::None);
    p.onShotStart(&d);
    TEST_ASSERT_EQUAL(Action::None, static_cast<int>(p.onShotEnd(false, 27000, 0, true)));
    TEST_ASSERT_FALSE(p.steaming());
}

void test_short_utility_or_drinkless_shots_do_nothing() {
    Planner p;
    const auto d = drink(drinks::AfterShot::Steam);
    p.onShotStart(&d);
    TEST_ASSERT_EQUAL(Action::None, static_cast<int>(p.onShotEnd(false, kMinShotMs, 0, true)));
    p.onShotStart(&d);
    TEST_ASSERT_EQUAL(Action::None, static_cast<int>(p.onShotEnd(true, 27000, 0, true)));
    p.onShotStart(nullptr);
    TEST_ASSERT_EQUAL(Action::None, static_cast<int>(p.onShotEnd(false, 27000, 0, true)));
}

void test_one_end_per_start() {
    Planner p;
    const auto d = drink(drinks::AfterShot::Steam);
    p.onShotStart(&d);
    p.onShotEnd(false, 27000, 0, true);
    TEST_ASSERT_EQUAL(Action::None, static_cast<int>(p.onShotEnd(false, 27000, 0, true)));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_steam_then_back_to_brew_after_the_timeout);
    RUN_TEST(test_leaving_steam_by_hand_cancels_the_return);
    RUN_TEST(test_a_drink_without_steam_does_nothing);
    RUN_TEST(test_short_utility_or_drinkless_shots_do_nothing);
    RUN_TEST(test_one_end_per_start);
    RUN_TEST(test_a_shot_stopped_by_hand_only_offers_steam);
    return UNITY_END();
}
