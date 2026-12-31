// Pins steam_refill: in Steam the pump runs from the moment the wand's knob opens until it is shut, at the rate at which
// steam leaves (fork/display/SteamRefill.h). The knob is read from the pressure, the rate from the heat balance.
#include <unity.h>

#include <cmath>
#include <string>
#include <vector>

#include <SteamLog.h>
#include <SteamRefill.h>

#include "steamings.h"

using namespace steam_refill;

void setUp() {}
void tearDown() {}

namespace {

constexpr float TARGET_C = 155.0f;
constexpr float CUTOFF_BAR = 2.0f;
constexpr float FLOW = 0.4f;

// The tracker fed one reading every 100 ms, as the control loop does.
struct Boiler {
    Tracker tracker;
    Settings set = {TARGET_C, CUTOFF_BAR, FLOW};
    Readings now = {4.2f, 155.0f, 15.4f, 0.0f}; // 15.4 % of 1300 W make up for the loss to the room
    uint32_t nowMs = 1000;
    Pump pump = {0.0f, 0.0f};
    float ml = 0.0f; // put back while open

    void pass() {
        nowMs += 100;
        pump = tracker.update(now, set, nowMs);
        now.pumpMlPerS = now.pressureBar < pump.limitBar ? pump.flowMlPerS : 0.0f;
        if (tracker.isOpen())
            ml += now.pumpMlPerS * 0.1f;
    }
    // The pressure and the temperature go to these values in a straight line.
    void go(float bar, float tempC, float seconds) {
        const int passes = static_cast<int>(std::lround(seconds * 10.0f));
        const float dBar = (bar - now.pressureBar) / passes, dTemp = (tempC - now.tempC) / passes;
        for (int i = 0; i < passes; i++) {
            now.pressureBar += dBar;
            now.tempC += dTemp;
            pass();
        }
    }
    void hold(float seconds) { go(now.pressureBar, now.tempC, seconds); }
};

void assertAtRest(const Boiler &b) {
    TEST_ASSERT_FALSE(b.tracker.isOpen());
    TEST_ASSERT_EQUAL_FLOAT(CUTOFF_BAR, b.pump.limitBar);
    TEST_ASSERT_EQUAL_FLOAT(FLOW, b.pump.flowMlPerS);
}

struct Replay {
    float openedAt = -1.0f, shutAt = -1.0f, ml = 0.0f;
    int openings = 0;
};

// Plays a recording back through the tracker, with straight lines between its frames.
template <size_t N> Replay replay(const Frame (&frames)[N], float targetC) {
    Boiler b;
    b.set.steamTargetC = targetC;
    b.now = {frames[0].pressureBar, frames[0].tempC, frames[0].heaterPercent, 0.0f};
    Replay r;
    for (size_t i = 1; i < N; i++) {
        const bool before = b.tracker.isOpen();
        b.now.heaterPercent = frames[i].heaterPercent;
        b.go(frames[i].pressureBar, frames[i].tempC, frames[i].second - frames[i - 1].second);
        if (!before && b.tracker.isOpen()) {
            r.openings++;
            r.openedAt = frames[i].second;
        }
        if (before && !b.tracker.isOpen())
            r.shutAt = frames[i].second;
    }
    r.ml = b.ml;
    return r;
}

void test_saturation_matches_the_steam_tables() {
    // Steam tables, absolute bar less 1.013: 120 C 1.985, 134 C 3.041, 145 C 4.155, 155 C 5.433, 170 C 7.917
    TEST_ASSERT_FLOAT_WITHIN(0.03f, 0.972f, saturationBar(120.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.03f, 2.028f, saturationBar(134.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.04f, 3.142f, saturationBar(145.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 4.420f, saturationBar(155.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.07f, 6.904f, saturationBar(170.0f));
    for (float c : {105.0f, 134.0f, 155.0f, 175.0f})
        TEST_ASSERT_FLOAT_WITHIN(0.05f, c, saturationC(saturationBar(c)));
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 100.0f, saturationC(-0.1f));
}

void test_no_steam_pressure_without_a_sane_target() {
    TEST_ASSERT_EQUAL_FLOAT(0.0f, saturationBar(100.0f));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, saturationBar(-300.0f));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, steamBar(NAN));
    TEST_ASSERT_EQUAL_FLOAT(MAX_STEAM_BAR, steamBar(400.0f));
}

void test_the_recorded_steamings_are_refilled_from_opening_to_shutting() {
    for (float target : {155.0f, 150.0f}) {
        const Replay wide = replay(WIDE_OPEN, target);
        TEST_ASSERT_EQUAL(1, wide.openings);
        TEST_ASSERT_FLOAT_WITHIN(1.0f, 29.0f, wide.openedAt);
        TEST_ASSERT_FLOAT_WITHIN(1.0f, 87.0f, wide.shutAt);
        TEST_ASSERT_FLOAT_WITHIN(2.5f, 25.0f, wide.ml);

        // The jug gained 21 g. The balance alone, with the heat that never came, would put back about 27 ml.
        const Replay barely = replay(BARELY_OPEN, target);
        TEST_ASSERT_EQUAL(1, barely.openings);
        TEST_ASSERT_FLOAT_WITHIN(1.0f, 296.0f, barely.openedAt);
        TEST_ASSERT_FLOAT_WITHIN(1.0f, 372.0f, barely.shutAt);
        TEST_ASSERT_FLOAT_WITHIN(2.0f, 18.0f, barely.ml);
    }
}

void test_a_jump_of_the_pressure_does_not_choke_the_flow() {
    // The rule before put back 11 ml here: the flow fell to its least with the jump and never came back
    const Replay r = replay(WITH_A_JUMP, 150.0f);
    TEST_ASSERT_EQUAL(1, r.openings);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 60.0f, r.openedAt);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 102.0f, r.shutAt);
    TEST_ASSERT_FLOAT_WITHIN(2.0f, 18.5f, r.ml);
}

void test_the_log_tells_a_steaming() {
    Log log;
    std::vector<std::string> lines;
    uint32_t nowMs = 0;
    const auto run = [&](int seconds, Readings now, bool inSteam, bool open) {
        for (int i = 0; i < seconds * 10; i++, nowMs += 100)
            if (const char *line = log.update(now, inSteam, open, nowMs))
                lines.emplace_back(line);
    };
    run(5, {0.1f, 93.0f, 5.0f, 2.0f}, false, false);
    TEST_ASSERT_EQUAL(0, lines.size());

    run(5, {12.0f, 150.0f, 100.0f, 0.0f}, true, false);
    TEST_ASSERT_EQUAL(1, lines.size());
    TEST_ASSERT_EQUAL_STRING("Steam bar/C/heater %/pump ml/s: 12.00/150.0/100/0.00 12.00/150.0/100/0.00 12.00/150.0/100/0.00 "
                             "12.00/150.0/100/0.00 12.00/150.0/100/0.00",
                             lines[0].c_str());

    lines.clear();
    run(20, {3.7f, 149.9f, 49.0f, 0.5f}, true, true);
    run(1, {5.1f, 141.6f, 75.0f, 0.0f}, true, false);
    TEST_ASSERT_EQUAL_STRING("Steam wand open: 3.70 bar, 149.9 C", lines[0].c_str());
    TEST_ASSERT_EQUAL(6, lines.size()); // the opening, four times five readings, the shutting
    TEST_ASSERT_EQUAL_STRING("Steam wand shut after 20 s: 5.10 bar, 141.6 C, 10.0 ml put back", lines[5].c_str());

    // Leaving Steam with the knob open ends the steaming, and the readings that did not fill a line follow
    lines.clear();
    run(2, {3.7f, 149.9f, 49.0f, 0.5f}, true, true);
    run(5, {3.0f, 140.0f, 0.0f, 0.0f}, false, false);
    TEST_ASSERT_EQUAL(3, lines.size());
    TEST_ASSERT_EQUAL_STRING("Steam wand shut after 2 s: 3.00 bar, 140.0 C, 1.0 ml put back", lines[1].c_str());
}

void test_a_shut_boiler_keeps_the_settings() {
    Boiler b;
    b.hold(30.0f);
    assertAtRest(b);
    b.go(3.9f, 152.0f, 30.0f); // it cools, 0.01 bar a second
    assertAtRest(b);
}

void test_the_heater_cycling_on_a_full_boiler_opens_nothing() {
    // The largest swing recorded with the knob shut: 0.25 bar a second up, 0.1 down
    Boiler b;
    b.go(11.0f, 159.0f, 20.0f);
    for (int i = 0; i < 3; i++) {
        b.go(7.3f, 146.0f, 37.0f);
        assertAtRest(b);
        b.go(11.0f, 160.0f, 15.0f);
        assertAtRest(b);
    }
}

void test_the_pump_runs_while_the_pressure_climbs_with_the_knob_open() {
    // The owner's complaint about the rule before: the heater brought the pressure back with the knob open, and the pump
    // stopped
    Boiler b;
    b.hold(10.0f);
    b.go(3.2f, 154.0f, 1.0f);
    TEST_ASSERT_TRUE(b.tracker.isOpen());
    b.now.heaterPercent = 80.0f;
    b.go(4.6f, 156.0f, 60.0f);
    TEST_ASSERT_TRUE(b.tracker.isOpen());
    TEST_ASSERT_GREATER_THAN_FLOAT(4.6f + 0.5f, b.pump.limitBar);
    // 1.04 kW, less 0.2 to the room and about 0.17 to warm the boiler and 0.15 to 0.2 the water, make about 0.23 g/s
    TEST_ASSERT_FLOAT_WITHIN(0.06f, 0.23f, b.pump.flowMlPerS);
    b.go(5.4f, 156.0f, 1.0f); // shut
    assertAtRest(b);
}

void test_the_flow_follows_the_pressure_drop() {
    // The same heater, a faster fall: more steam leaves
    float flow[2];
    for (int i = 0; i < 2; i++) {
        Boiler b;
        b.hold(10.0f);
        b.go(3.4f, 154.0f, 1.0f);
        b.now.heaterPercent = 40.0f;
        b.go(i == 0 ? 3.2f : 2.6f, 150.0f, 10.0f);
        flow[i] = b.pump.flowMlPerS;
    }
    TEST_ASSERT_GREATER_THAN_FLOAT(flow[0] + 0.1f, flow[1]);
}

void test_a_gently_turned_knob_opens_and_shuts_too() {
    Boiler b;
    b.hold(10.0f);
    b.now.heaterPercent = 30.0f;
    b.go(3.7f, 153.0f, 8.0f); // 0.06 bar a second, no step
    TEST_ASSERT_TRUE(b.tracker.isOpen());
    b.go(3.0f, 148.0f, 15.0f);
    TEST_ASSERT_TRUE(b.tracker.isOpen());
    b.now.heaterPercent = 60.0f;
    b.go(4.4f, 155.0f, 14.0f); // the heat all warms the boiler: no steam leaves
    assertAtRest(b);
}

void test_missing_heat_is_left_out_of_the_balance() {
    // Shut and asked for 45 %, the boiler cools as with the heater off. Once open, only the cooling makes steam.
    Boiler b;
    b.now.pressureBar = 9.5f;
    b.now.heaterPercent = 45.0f;
    b.go(9.0f, 152.0f, 10.0f);
    TEST_ASSERT_FALSE(b.tracker.isHeatArriving());
    b.go(4.6f, 150.0f, 2.0f);
    b.now.heaterPercent = 70.0f;
    b.go(3.6f, 144.0f, 8.0f);
    TEST_ASSERT_TRUE(b.tracker.isOpen());
    TEST_ASSERT_FALSE(b.tracker.isHeatArriving());
    TEST_ASSERT_LESS_THAN_FLOAT(0.3f, b.pump.flowMlPerS);
    // The pressure climbs with the knob open: only heat does that
    b.go(3.7f, 145.0f, 8.0f);
    TEST_ASSERT_TRUE(b.tracker.isHeatArriving());
    TEST_ASSERT_TRUE(b.tracker.isOpen());
}

void test_heat_that_goes_missing_with_the_knob_open_raises_the_flow_only_slowly() {
    Boiler b;
    b.hold(10.0f);
    b.go(3.2f, 154.0f, 1.0f);
    b.now.heaterPercent = 60.0f;
    b.go(3.21f, 154.0f, 20.0f);
    const float before = b.tracker.steamGPerS(0.0f);
    b.now.heaterPercent = 90.0f; // asked for more, and the pressure falls all the same
    b.go(2.8f, 150.0f, 10.0f);
    // Per bar of absolute pressure, over 10 s
    TEST_ASSERT_LESS_OR_EQUAL_FLOAT(before + UP_PER_S * 10.0f * 1.05f, b.tracker.steamGPerS(0.0f));
}

void test_the_flow_stays_within_the_settings_reach() {
    Boiler b;
    b.go(9.0f, 155.0f, 10.0f);
    b.go(7.0f, 155.0f, 1.0f);
    TEST_ASSERT_EQUAL_FLOAT(FLOW, b.pump.flowMlPerS); // full of water: no more than the setting
    b.go(3.0f, 155.0f, 3.0f);
    TEST_ASSERT_EQUAL_FLOAT(FLOW * MOST_FLOW, b.pump.flowMlPerS);
    // The assist switched off in the settings stays off
    Boiler off;
    off.set.flowMlPerS = 0.0f;
    off.hold(5.0f);
    off.go(3.0f, 155.0f, 1.0f);
    off.hold(3.0f);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, off.pump.flowMlPerS);
}

void test_the_limit_follows_the_pressure_down_and_not_up() {
    Boiler b;
    b.go(9.0f, 155.0f, 10.0f);
    b.go(7.0f, 155.0f, 1.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.3f, 7.0f + HEADROOM_BAR, b.pump.limitBar);
    b.go(3.5f, 155.0f, 3.0f);
    const float least = steamBar(TARGET_C) + HEADROOM_BAR;
    TEST_ASSERT_FLOAT_WITHIN(0.06f, least, b.pump.limitBar);
    b.now.heaterPercent = 100.0f;
    b.go(5.5f, 160.0f, 30.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.06f, least, b.pump.limitBar);
    // A wild target asks for no more than the top
    Boiler wild;
    wild.set.steamTargetC = 400.0f;
    wild.hold(5.0f);
    wild.go(3.0f, 155.0f, 1.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.06f, MAX_STEAM_BAR + HEADROOM_BAR, wild.pump.limitBar);
}

void test_a_cutoff_of_zero_stays_no_limit() {
    Boiler b;
    b.set.cutoffBar = 0.0f;
    b.hold(5.0f);
    b.go(3.0f, 155.0f, 1.0f);
    TEST_ASSERT_FALSE(b.tracker.isOpen());
    TEST_ASSERT_EQUAL_FLOAT(0.0f, b.pump.limitBar);
    TEST_ASSERT_EQUAL_FLOAT(FLOW, b.pump.flowMlPerS);
}

void test_a_missing_reading_changes_nothing() {
    Boiler b;
    b.now.pressureBar = NAN;
    b.pass();
    assertAtRest(b);
    b.now.pressureBar = 4.2f;
    b.hold(5.0f);
    b.go(3.2f, 154.0f, 1.0f);
    const Pump before = b.pump;
    const Readings good = b.now;
    b.now.heaterPercent = NAN;
    b.pass();
    TEST_ASSERT_TRUE(b.tracker.isOpen());
    TEST_ASSERT_EQUAL_FLOAT(before.flowMlPerS, b.pump.flowMlPerS);
    TEST_ASSERT_EQUAL_FLOAT(before.limitBar, b.pump.limitBar);
    b.now = good;
    b.pass();
    TEST_ASSERT_TRUE(b.tracker.isOpen());
}

void test_a_new_steaming_starts_from_what_it_finds() {
    Boiler b;
    b.hold(5.0f);
    b.go(3.2f, 154.0f, 1.0f);
    TEST_ASSERT_TRUE(b.tracker.isOpen());
    b.tracker.reset();
    b.hold(5.0f);
    assertAtRest(b);
}

} // namespace

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_saturation_matches_the_steam_tables);
    RUN_TEST(test_no_steam_pressure_without_a_sane_target);
    RUN_TEST(test_the_recorded_steamings_are_refilled_from_opening_to_shutting);
    RUN_TEST(test_a_jump_of_the_pressure_does_not_choke_the_flow);
    RUN_TEST(test_the_log_tells_a_steaming);
    RUN_TEST(test_a_shut_boiler_keeps_the_settings);
    RUN_TEST(test_the_heater_cycling_on_a_full_boiler_opens_nothing);
    RUN_TEST(test_the_pump_runs_while_the_pressure_climbs_with_the_knob_open);
    RUN_TEST(test_the_flow_follows_the_pressure_drop);
    RUN_TEST(test_a_gently_turned_knob_opens_and_shuts_too);
    RUN_TEST(test_missing_heat_is_left_out_of_the_balance);
    RUN_TEST(test_heat_that_goes_missing_with_the_knob_open_raises_the_flow_only_slowly);
    RUN_TEST(test_the_flow_stays_within_the_settings_reach);
    RUN_TEST(test_the_limit_follows_the_pressure_down_and_not_up);
    RUN_TEST(test_a_cutoff_of_zero_stays_no_limit);
    RUN_TEST(test_a_missing_reading_changes_nothing);
    RUN_TEST(test_a_new_steaming_starts_from_what_it_finds);
    return UNITY_END();
}
