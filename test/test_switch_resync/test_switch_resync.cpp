// Pins SwitchResync (src/display/core/SwitchResync.h, T-69): a latching brew or steam switch that is already on when the
// controller link comes up is not a new press. Also how ButtonHandler passes that on with GM_SWITCH_RESYNC set.
// Host-side, no ESP32/Arduino runtime: pio test -e native -f test_switch_resync.

#define GM_SWITCH_RESYNC 1

#include <unity.h>

#include <vector>

#include "display/core/ButtonHandler.cpp"

using Verdict = SwitchResync::Verdict;
using Event = ButtonHandler::Event;

namespace {

constexpr uint8_t BREW = 0;
constexpr uint8_t STEAM = 1;
constexpr bool ON = true;
constexpr bool OFF = false;
constexpr bool LATCHING = true;
constexpr bool MOMENTARY = false;
constexpr uint32_t UP = 10000;         // when the link came up
constexpr uint32_t REPORT = UP + 1200; // when a restarted controller's first read lands
constexpr uint32_t LATE = UP + SwitchResync::WINDOW_MS;

void expectVerdict(Verdict expected, Verdict actual) {
    TEST_ASSERT_EQUAL_INT(static_cast<int>(expected), static_cast<int>(actual));
}

struct Rig {
    ButtonHandler handler;
    std::vector<std::pair<uint8_t, Event>> events;
    unsigned long now = UP;

    explicit Rig(const ButtonHandler::Config &cfg) {
        handler.setConfig(cfg);
        handler.setCallback([this](uint8_t index, Event event) { events.emplace_back(index, event); });
    }
    void linkUp() { handler.onLinkUp(now); }
    void raw(uint8_t index, bool pressed) { handler.onRawState(index, pressed, now); }
    void advance(unsigned long ms) { // 50 ms ticks, as the main loop runs
        const unsigned long until = now + ms;
        while (now < until) {
            now += 50;
            handler.loop(now);
        }
    }
    void expect(std::initializer_list<std::pair<uint8_t, Event>> expected) {
        TEST_ASSERT_EQUAL_MESSAGE(expected.size(), events.size(), "event count");
        size_t i = 0;
        for (const auto &e : expected) {
            TEST_ASSERT_EQUAL_MESSAGE(e.first, events[i].first, "button index");
            TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(e.second), static_cast<int>(events[i].second), "event kind");
            i++;
        }
        events.clear();
    }
};

ButtonHandler::Config latching(bool combo = false) {
    ButtonHandler::Config cfg;
    cfg.combo = combo;
    return cfg;
}

ButtonHandler::Config momentary() {
    ButtonHandler::Config cfg;
    cfg.momentary = true;
    return cfg;
}

} // namespace

void setUp() { /* no shared fixture state */ }
void tearDown() { /* no shared fixture state */ }

// --- SwitchResync: the decision ------------------------------------------------

void test_before_any_link_up_every_report_is_an_edge() {
    SwitchResync r;
    expectVerdict(Verdict::EDGE, r.classify(BREW, ON, LATCHING, 100));
    expectVerdict(Verdict::EDGE, r.classify(BREW, OFF, LATCHING, 200));
}

void test_a_switch_on_at_link_up_is_found_on_not_pressed() {
    SwitchResync r;
    r.linkUp(UP);
    expectVerdict(Verdict::FOUND_ON, r.classify(BREW, ON, LATCHING, REPORT));
    TEST_ASSERT_TRUE(r.isFoundOn(BREW));
}

void test_a_switch_found_on_acts_only_after_off_then_on() {
    SwitchResync r;
    r.linkUp(UP);
    expectVerdict(Verdict::FOUND_ON, r.classify(STEAM, ON, LATCHING, REPORT));
    expectVerdict(Verdict::IGNORE, r.classify(STEAM, ON, LATCHING, REPORT + 100));
    expectVerdict(Verdict::IGNORE, r.classify(STEAM, ON, LATCHING, LATE + 60000)); // no time limit on the wait for off
    expectVerdict(Verdict::EDGE, r.classify(STEAM, OFF, LATCHING, LATE + 61000));
    TEST_ASSERT_FALSE(r.isFoundOn(STEAM));
    expectVerdict(Verdict::EDGE, r.classify(STEAM, ON, LATCHING, LATE + 62000));
}

void test_a_switch_off_at_link_up_is_an_edge_and_its_next_on_a_press() {
    SwitchResync r;
    r.linkUp(UP);
    expectVerdict(Verdict::EDGE, r.classify(BREW, OFF, LATCHING, REPORT));
    expectVerdict(Verdict::EDGE, r.classify(BREW, ON, LATCHING, REPORT + 500)); // inside the window, but the second report
}

void test_the_window_ends_after_window_ms() {
    SwitchResync inside;
    inside.linkUp(UP);
    expectVerdict(Verdict::FOUND_ON, inside.classify(BREW, ON, LATCHING, LATE - 1));
    SwitchResync after;
    after.linkUp(UP);
    expectVerdict(Verdict::EDGE, after.classify(BREW, ON, LATCHING, LATE));
}

void test_a_link_back_without_a_controller_restart_counts_the_owners_flip_after_the_window() {
    SwitchResync r; // the module restarted, the controller ran on and reports nothing
    r.linkUp(UP);
    expectVerdict(Verdict::EDGE, r.classify(BREW, ON, LATCHING, LATE + 3000));
}

void test_a_flip_inside_the_window_is_taken_for_the_initial_state() {
    SwitchResync r; // the documented cost: the user flips off and on again
    r.linkUp(UP);
    expectVerdict(Verdict::FOUND_ON, r.classify(BREW, ON, LATCHING, UP + 300));
    expectVerdict(Verdict::EDGE, r.classify(BREW, OFF, LATCHING, UP + 2000));
    expectVerdict(Verdict::EDGE, r.classify(BREW, ON, LATCHING, UP + 2500));
}

void test_momentary_buttons_are_left_as_they_were() {
    SwitchResync r;
    r.linkUp(UP);
    expectVerdict(Verdict::EDGE, r.classify(BREW, ON, MOMENTARY, REPORT));
    TEST_ASSERT_FALSE(r.isFoundOn(BREW));
    expectVerdict(Verdict::EDGE, r.classify(BREW, OFF, MOMENTARY, REPORT + 100));
}

void test_each_switch_has_its_own_first_report() {
    SwitchResync r;
    r.linkUp(UP);
    expectVerdict(Verdict::EDGE, r.classify(BREW, OFF, LATCHING, REPORT));
    expectVerdict(Verdict::FOUND_ON, r.classify(STEAM, ON, LATCHING, REPORT + 1));
    expectVerdict(Verdict::FOUND_ON, r.classify(2, ON, LATCHING, REPORT + 2)); // a dual boiler's water switch
}

void test_each_link_up_starts_again() {
    SwitchResync r;
    r.linkUp(UP);
    expectVerdict(Verdict::EDGE, r.classify(BREW, OFF, LATCHING, REPORT));
    expectVerdict(Verdict::EDGE, r.classify(BREW, ON, LATCHING, LATE + 1000)); // the user's shot
    const uint32_t up2 = LATE + 20000;                                         // the controller restarts mid-shot
    r.linkUp(up2);
    expectVerdict(Verdict::FOUND_ON, r.classify(BREW, ON, LATCHING, up2 + 1200));
}

void test_a_switch_still_on_at_a_second_restart_stays_ignored() {
    SwitchResync r;
    r.linkUp(UP);
    expectVerdict(Verdict::FOUND_ON, r.classify(BREW, ON, LATCHING, REPORT));
    r.linkUp(LATE + 1000);
    expectVerdict(Verdict::IGNORE, r.classify(BREW, ON, LATCHING, LATE + 2200));
    expectVerdict(Verdict::EDGE, r.classify(BREW, OFF, LATCHING, LATE + 9000));
}

void test_a_switch_turned_off_during_a_restart_is_free_again() {
    SwitchResync r;
    r.linkUp(UP);
    expectVerdict(Verdict::FOUND_ON, r.classify(BREW, ON, LATCHING, REPORT));
    r.linkUp(LATE + 1000);
    expectVerdict(Verdict::EDGE, r.classify(BREW, OFF, LATCHING, LATE + 2200));
    expectVerdict(Verdict::EDGE, r.classify(BREW, ON, LATCHING, LATE + 9000));
}

void test_a_link_back_without_a_report_frees_a_switch_found_on() {
    SwitchResync r;
    r.linkUp(UP);
    expectVerdict(Verdict::FOUND_ON, r.classify(BREW, ON, LATCHING, REPORT));
    const uint32_t up2 = LATE + 20000; // a short link loss: the report of the flip to off was dropped with it
    r.linkUp(up2);
    expectVerdict(Verdict::EDGE, r.classify(BREW, ON, LATCHING, up2 + SwitchResync::WINDOW_MS + 1000));
}

void test_other_indices_pass_through() {
    SwitchResync r;
    r.linkUp(UP);
    expectVerdict(Verdict::EDGE, r.classify(SwitchResync::COUNT, ON, LATCHING, REPORT));
    TEST_ASSERT_FALSE(r.isFoundOn(SwitchResync::COUNT));
}

void test_the_window_survives_the_millis_wrap() {
    SwitchResync r;
    const uint32_t up = 0xFFFFF000u; // 4,096 ms before the 32-bit millis() wraps
    r.linkUp(up);
    expectVerdict(Verdict::FOUND_ON, r.classify(BREW, ON, LATCHING, up + 1200u));
    expectVerdict(Verdict::EDGE, r.classify(STEAM, ON, LATCHING, up + SwitchResync::WINDOW_MS));
}

// --- ButtonHandler with GM_SWITCH_RESYNC ------------------------------------------

void test_handler_without_a_link_up_presses_as_before() {
    Rig rig(latching());
    rig.raw(BREW, ON);
    rig.expect({{BREW, Event::PRESS}});
    rig.raw(BREW, OFF);
    rig.expect({{BREW, Event::RELEASE}});
}

void test_handler_reports_found_on_then_release_then_press() {
    Rig rig(latching());
    rig.linkUp();
    rig.advance(1200);
    rig.raw(BREW, ON);
    rig.expect({{BREW, Event::FOUND_ON}});
    rig.raw(BREW, ON); // a duplicate report starts nothing either
    rig.expect({});
    rig.raw(BREW, OFF); // the switch counts as on, so turning it off is a release
    rig.expect({{BREW, Event::RELEASE}});
    rig.raw(BREW, ON);
    rig.expect({{BREW, Event::PRESS}});
}

void test_handler_a_switch_on_through_a_restart_is_not_pressed_twice() {
    Rig rig(latching());
    rig.linkUp();
    rig.advance(6000);
    rig.raw(STEAM, ON); // the user's flip: Steam
    rig.expect({{STEAM, Event::PRESS}});
    rig.advance(60000);
    rig.linkUp(); // the controller restarted; the module went to Standby
    rig.advance(1200);
    rig.raw(STEAM, ON);
    rig.expect({{STEAM, Event::FOUND_ON}});
    rig.raw(STEAM, OFF);
    rig.expect({{STEAM, Event::RELEASE}});
}

void test_handler_after_the_window_a_flip_is_a_press() {
    Rig rig(latching());
    rig.linkUp();
    rig.advance(SwitchResync::WINDOW_MS);
    rig.raw(BREW, ON);
    rig.expect({{BREW, Event::PRESS}});
}

void test_handler_both_switches_found_on_never_make_a_combo() {
    Rig rig(latching(true));
    rig.linkUp();
    rig.advance(1200);
    rig.raw(BREW, ON);
    rig.raw(STEAM, ON);
    rig.advance(400); // past the combo window
    rig.expect({{BREW, Event::FOUND_ON}, {STEAM, Event::FOUND_ON}});
    rig.raw(BREW, OFF);
    rig.expect({{BREW, Event::RELEASE}});
}

void test_handler_a_combo_held_through_a_restart_stays_the_combo() {
    Rig rig(latching(true));
    rig.linkUp();
    rig.advance(6000);
    rig.raw(BREW, ON);
    rig.raw(STEAM, ON);
    rig.expect({{ButtonHandler::COMBO_BUTTON, Event::PRESS}});
    rig.advance(60000);
    rig.linkUp(); // the controller restarted with both switches on
    rig.advance(1200);
    rig.raw(BREW, ON);
    rig.raw(STEAM, ON);
    rig.expect({});      // both still belong to the combo, which counts as pressed: nothing acts
    rig.raw(STEAM, OFF); // the first release ends the combo, so a combo set to steam clears its warning
    rig.expect({{ButtonHandler::COMBO_BUTTON, Event::RELEASE}});
    rig.raw(BREW, OFF); // and the other release is swallowed, as in any combo
    rig.expect({});
    rig.raw(BREW, ON);
    rig.raw(STEAM, ON);
    rig.expect({{ButtonHandler::COMBO_BUTTON, Event::PRESS}}); // a new combo works as usual
}

void test_handler_a_combo_ends_when_one_switch_was_turned_off_during_the_restart() {
    Rig rig(latching(true));
    rig.linkUp();
    rig.advance(6000);
    rig.raw(BREW, ON);
    rig.raw(STEAM, ON);
    rig.expect({{ButtonHandler::COMBO_BUTTON, Event::PRESS}});
    rig.advance(60000);
    rig.linkUp();
    rig.advance(1200);
    rig.raw(BREW, OFF); // the first release of a combo ends it, as in any combo
    rig.expect({{ButtonHandler::COMBO_BUTTON, Event::RELEASE}});
    rig.raw(STEAM, ON); // still the combo's: nothing acts
    rig.expect({});
    rig.raw(STEAM, OFF); // swallowed, as the second release of a combo always is
    rig.expect({});
    rig.raw(STEAM, ON);
    rig.advance(400); // past the combo window
    rig.expect({{STEAM, Event::PRESS}});
}

void test_handler_momentary_buttons_click_as_before() {
    Rig rig(momentary());
    rig.linkUp();
    rig.advance(1200);
    rig.raw(BREW, ON);
    rig.expect({{BREW, Event::CLICK}});
    rig.raw(BREW, OFF);
    rig.expect({{BREW, Event::CLICK_END}});
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_before_any_link_up_every_report_is_an_edge);
    RUN_TEST(test_a_switch_on_at_link_up_is_found_on_not_pressed);
    RUN_TEST(test_a_switch_found_on_acts_only_after_off_then_on);
    RUN_TEST(test_a_switch_off_at_link_up_is_an_edge_and_its_next_on_a_press);
    RUN_TEST(test_the_window_ends_after_window_ms);
    RUN_TEST(test_a_link_back_without_a_controller_restart_counts_the_owners_flip_after_the_window);
    RUN_TEST(test_a_flip_inside_the_window_is_taken_for_the_initial_state);
    RUN_TEST(test_momentary_buttons_are_left_as_they_were);
    RUN_TEST(test_each_switch_has_its_own_first_report);
    RUN_TEST(test_each_link_up_starts_again);
    RUN_TEST(test_a_switch_still_on_at_a_second_restart_stays_ignored);
    RUN_TEST(test_a_switch_turned_off_during_a_restart_is_free_again);
    RUN_TEST(test_a_link_back_without_a_report_frees_a_switch_found_on);
    RUN_TEST(test_other_indices_pass_through);
    RUN_TEST(test_the_window_survives_the_millis_wrap);
    RUN_TEST(test_handler_without_a_link_up_presses_as_before);
    RUN_TEST(test_handler_reports_found_on_then_release_then_press);
    RUN_TEST(test_handler_a_switch_on_through_a_restart_is_not_pressed_twice);
    RUN_TEST(test_handler_after_the_window_a_flip_is_a_press);
    RUN_TEST(test_handler_both_switches_found_on_never_make_a_combo);
    RUN_TEST(test_handler_a_combo_held_through_a_restart_stays_the_combo);
    RUN_TEST(test_handler_a_combo_ends_when_one_switch_was_turned_off_during_the_restart);
    RUN_TEST(test_handler_momentary_buttons_click_as_before);
    return UNITY_END();
}
