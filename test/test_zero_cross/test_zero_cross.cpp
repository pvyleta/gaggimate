// Unit tests: the zero-cross watchdog of the pump's gate (ports/stm32/stm32_compat/src/gm_zero_cross_logic.h; the gap it closes
// is in docs/fork/STM32-PORT.md section 16, T-71).
// Host-side, no FreeRTOS or Arduino runtime: pio test -e native -f test_zero_cross.
//
// The tests drive the watchdog the way src/controller/stm32_zero_cross.cpp does, together with a model of PSM's interrupt
// (.pio/libdeps/controller-stm32-blackpill/PSM/src/PSM.cpp: the 4 ms debounce, the divider, the level accumulator, and the gate
// that changes only at a deciding edge). Edge times are in microseconds, so 60 Hz half-cycles are not rounded; millis() is
// their floor, and the tick runs at each millisecond.

#include <unity.h>

#include <stdint.h>

#include "../../ports/stm32/stm32_compat/src/gm_zero_cross_logic.h"

using namespace zero_cross;

namespace {

constexpr uint64_t HALF_50HZ_US = 10000;
constexpr uint64_t HALF_60HZ_US = 8333;            // 8333.3; the 0.3 us drift over a run does not matter here
constexpr uint32_t BOUND_MS = EDGE_TIMEOUT_MS + 2; // a cut comes 26 to 27 ms after the last edge

// PSM's interrupt with stm32_zero_cross.cpp's hook in front of it. `level` is what DimmedPump last set (PSM::set through
// WatchedPsm, so also the demand). While the watchdog is latched the hook sets PSM's own level to 0 before PSM decides;
// DimmedPump sets its level again at its next pass, and the next edge zeroes it again, so a deciding edge always sees 0.
struct PsmModel {
    unsigned level = 0;
    unsigned divider = 1;
    unsigned dividerCounter = 1;
    unsigned accumulator = 0;
    bool gate = false;
    bool accepted = false;
    uint32_t lastAcceptedMs = 0;

    void edge(Watchdog &watchdog, uint32_t ms) {
        if (accepted && ms - lastAcceptedMs < 4) // interruptMinTimeDiff = 4 in DimmedPump
            return;
        accepted = true;
        lastAcceptedMs = ms;
        const unsigned value = watchdog.edge(ms) ? 0 : level;
        if (dividerCounter >= divider - 1) {
            dividerCounter -= divider - 1;
            accumulator += value;
            gate = accumulator >= 100;
            if (gate)
                accumulator -= 100;
        } else {
            dividerCounter++;
        }
    }
};

struct Sim {
    Watchdog watchdog;
    PsmModel psm;
    uint64_t nowUs = 0;
    uint64_t nextTickUs = 1000;
    bool edgeSeen = false;
    uint32_t lastEdgeMs = 0;
    uint32_t faults = 0;
    uint32_t firstFaultMs = UINT32_MAX;
    uint32_t cuts = 0;
    uint32_t longestHighWithoutEdgeMs = 0; // the hazard: how long the gate stayed high with no edge

    explicit Sim(unsigned divider = 1, uint64_t startUs = 0) : nowUs(startUs), nextTickUs((startUs / 1000 + 1) * 1000) {
        psm.divider = divider;
    }

    static uint32_t ms(uint64_t us) { return static_cast<uint32_t>(us / 1000); }

    void tick(uint32_t now) {
        const bool wasHigh = psm.gate;
        const TickResult result = watchdog.tick(now, psm.gate, psm.level > 0);
        if (result.cutGate) {
            psm.gate = false;
            ++cuts;
        }
        if (result.fault) {
            ++faults;
            if (firstFaultMs == UINT32_MAX)
                firstFaultMs = now;
        }
        if (wasHigh) {
            const uint32_t held = edgeSeen ? now - lastEdgeMs : now;
            if (held > longestHighWithoutEdgeMs)
                longestHighWithoutEdgeMs = held;
        }
    }

    // Advances to `untilUs`, with an edge every `periodUs` from `firstEdgeUs` on (none if periodUs is 0); `missing(n)` drops
    // the n-th edge of this call.
    template <typename Missing> void run(uint64_t untilUs, uint64_t periodUs, uint64_t firstEdgeUs, Missing missing) {
        uint64_t nextEdgeUs = firstEdgeUs;
        uint32_t edgeIndex = 0;
        while (true) {
            const bool edgeNext = periodUs != 0 && nextEdgeUs <= nextTickUs; // an edge before a tick at the same time
            const uint64_t at = edgeNext ? nextEdgeUs : nextTickUs;
            if (at > untilUs)
                break;
            nowUs = at;
            if (edgeNext) {
                if (!missing(edgeIndex)) {
                    psm.edge(watchdog, ms(at));
                    edgeSeen = true;
                    lastEdgeMs = ms(at);
                }
                ++edgeIndex;
                nextEdgeUs += periodUs;
            } else {
                tick(ms(at));
                nextTickUs += 1000;
            }
        }
        nowUs = untilUs;
    }

    void edges(uint64_t untilUs, uint64_t periodUs) {
        run(untilUs, periodUs, nextEdgeAfter(periodUs), [](uint32_t) { return false; });
    }
    void quiet(uint64_t untilUs) {
        run(untilUs, 0, 0, [](uint32_t) { return false; });
    }

    // Edges keep their phase: the next one after now on a grid of `periodUs` from 0.
    uint64_t nextEdgeAfter(uint64_t periodUs) const { return (nowUs / periodUs + 1) * periodUs; }
};

// ---- normal running ----------------------------------------------------------------------------------------------

void test_full_power_at_50hz_never_trips() {
    Sim sim(2); // about 100 edges a second: DimmedPump::setup() divides by 2
    sim.psm.level = 100;
    sim.edges(600ull * 1000 * 1000, HALF_50HZ_US); // ten minutes
    TEST_ASSERT_EQUAL_UINT32(0, sim.faults);
    TEST_ASSERT_EQUAL_UINT32(0, sim.cuts);
    TEST_ASSERT_TRUE(sim.psm.gate);
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(11, sim.longestHighWithoutEdgeMs);
}

void test_every_power_at_50hz_and_60hz_never_trips() {
    const uint64_t periods[] = {HALF_50HZ_US, HALF_60HZ_US};
    for (uint64_t period : periods) {
        for (unsigned divider = 1; divider <= 2; ++divider) {
            for (unsigned level = 0; level <= 100; level += 5) {
                Sim sim(divider);
                sim.psm.level = level;
                sim.edges(5ull * 1000 * 1000, period);
                TEST_ASSERT_EQUAL_UINT32(0, sim.faults);
                TEST_ASSERT_EQUAL_UINT32(0, sim.cuts);
            }
        }
    }
}

void test_one_missing_edge_never_trips() {
    const uint64_t periods[] = {HALF_50HZ_US, HALF_60HZ_US};
    for (uint64_t period : periods) {
        Sim sim(2);
        sim.psm.level = 100;
        // every 7th edge missing, never two in a row
        sim.run(60ull * 1000 * 1000, period, period, [](uint32_t n) { return n % 7 == 3; });
        TEST_ASSERT_EQUAL_UINT32(0, sim.faults);
        TEST_ASSERT_EQUAL_UINT32(0, sim.cuts);
    }
}

void test_timeout_lies_between_two_and_three_half_cycles_at_50hz() {
    TEST_ASSERT_GREATER_THAN_UINT32(2 * HALF_50HZ_US / 1000 + 1, EDGE_TIMEOUT_MS); // one missing edge, plus rounding
    TEST_ASSERT_LESS_THAN_UINT32(3 * HALF_50HZ_US / 1000 - 2, EDGE_TIMEOUT_MS);    // cut before the third edge is due
}

// ---- edges stop ----------------------------------------------------------------------------------------------------

// The gap the watchdog closes: the gate high during a shot, then no more edges while mains still reaches the triac.
void test_edges_stop_with_the_gate_high_cut_and_fault_within_the_bound() {
    const uint64_t periods[] = {HALF_50HZ_US, HALF_60HZ_US};
    for (uint64_t period : periods) {
        for (unsigned divider = 1; divider <= 2; ++divider) {
            Sim sim(divider);
            sim.psm.level = 100;
            sim.edges(2ull * 1000 * 1000, period);
            TEST_ASSERT_TRUE(sim.psm.gate);
            const uint32_t lastEdge = sim.lastEdgeMs;
            sim.quiet(sim.nowUs + 1000ull * 1000);
            TEST_ASSERT_FALSE(sim.psm.gate);
            TEST_ASSERT_EQUAL_UINT32(1, sim.faults);
            TEST_ASSERT_EQUAL_UINT32(1, sim.cuts);
            TEST_ASSERT_EQUAL_UINT32(lastEdge + EDGE_TIMEOUT_MS + 1, sim.firstFaultMs);
            TEST_ASSERT_LESS_OR_EQUAL_UINT32(BOUND_MS, sim.longestHighWithoutEdgeMs);
            TEST_ASSERT_TRUE(sim.watchdog.trip().gateHigh);
            TEST_ASSERT_TRUE(sim.watchdog.trip().demand);
            TEST_ASSERT_TRUE(sim.watchdog.trip().edgeSeen);
            TEST_ASSERT_EQUAL_UINT32(EDGE_TIMEOUT_MS + 1, sim.watchdog.trip().sinceEdgeMs);
        }
    }
}

// The off paths set level 0; with no edge after that, PSM never lowers the gate, and the watchdog must.
void test_off_command_without_edges_is_still_cut() {
    Sim sim(2);
    sim.psm.level = 100;
    sim.edges(1000ull * 1000, HALF_50HZ_US);
    sim.psm.level = 0; // stopOutputs(): demand off, but the gate stays as PSM left it
    sim.quiet(sim.nowUs + 1000ull * 1000);
    TEST_ASSERT_FALSE(sim.psm.gate);
    TEST_ASSERT_EQUAL_UINT32(1, sim.faults); // the gate was high
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(BOUND_MS, sim.longestHighWithoutEdgeMs);
    TEST_ASSERT_FALSE(sim.watchdog.trip().demand);
}

void test_two_missing_edges_trip_at_50hz() {
    Sim sim(2);
    sim.psm.level = 100;
    sim.edges(1000ull * 1000, HALF_50HZ_US);
    const uint64_t resume = sim.nowUs + 3 * HALF_50HZ_US - sim.nowUs % HALF_50HZ_US; // the third edge after the last
    sim.quiet(resume - 1);
    TEST_ASSERT_EQUAL_UINT32(1, sim.faults);
    TEST_ASSERT_FALSE(sim.psm.gate);
}

void test_edges_stop_at_part_power_fault_even_with_the_gate_low() {
    Sim sim(2);
    sim.psm.level = 30;
    sim.edges(1000ull * 1000, HALF_50HZ_US);
    while (sim.psm.gate) // stop the edges on a skipped cycle
        sim.edges(sim.nowUs + HALF_50HZ_US, HALF_50HZ_US);
    const uint32_t lastEdge = sim.lastEdgeMs;
    sim.quiet(sim.nowUs + 1000ull * 1000);
    TEST_ASSERT_EQUAL_UINT32(1, sim.faults);
    TEST_ASSERT_EQUAL_UINT32(lastEdge + EDGE_TIMEOUT_MS + 1, sim.firstFaultMs);
    TEST_ASSERT_FALSE(sim.watchdog.trip().gateHigh);
    TEST_ASSERT_TRUE(sim.watchdog.trip().demand);
}

void test_edges_stop_with_the_pump_off_is_no_fault() {
    Sim sim(2);
    sim.edges(2ull * 1000 * 1000, HALF_50HZ_US);
    sim.quiet(sim.nowUs + 60ull * 1000 * 1000);
    TEST_ASSERT_EQUAL_UINT32(0, sim.faults);
    TEST_ASSERT_EQUAL_UINT32(0, sim.cuts);
    TEST_ASSERT_TRUE(sim.watchdog.lost());
    TEST_ASSERT_FALSE(sim.watchdog.latched());
}

// The detector died while the machine was idle: the next shot is a fault at once, and the gate never comes on.
void test_pump_asked_to_run_after_the_edges_stopped_is_a_fault() {
    Sim sim(2);
    sim.edges(2ull * 1000 * 1000, HALF_50HZ_US);
    sim.quiet(sim.nowUs + 10ull * 1000 * 1000);
    TEST_ASSERT_EQUAL_UINT32(0, sim.faults);
    sim.psm.level = 100;
    const uint32_t asked = Sim::ms(sim.nowUs);
    sim.quiet(sim.nowUs + 1000ull * 1000);
    TEST_ASSERT_EQUAL_UINT32(1, sim.faults);
    TEST_ASSERT_EQUAL_UINT32(asked + 1, sim.firstFaultMs);
    TEST_ASSERT_EQUAL_UINT32(0, sim.cuts);
    TEST_ASSERT_FALSE(sim.psm.gate);
}

// ---- boot ----------------------------------------------------------------------------------------------------------

// No mains at boot (a board on the bench, unplugged): the pump stays off and nothing is reported.
void test_boot_without_edges_asks_for_the_pump_without_a_fault() {
    Sim sim(1); // the start-up count read 0, so no divider
    sim.quiet(30ull * 1000 * 1000);
    sim.psm.level = 100;
    sim.quiet(sim.nowUs + 30ull * 1000 * 1000);
    TEST_ASSERT_EQUAL_UINT32(0, sim.faults);
    TEST_ASSERT_EQUAL_UINT32(0, sim.cuts);
    TEST_ASSERT_FALSE(sim.psm.gate);
}

// Mains switched on after a boot without it (L-172): the watchdog arms with the first edges and the pump runs normally.
void test_edges_that_start_after_boot_run_the_pump_normally() {
    Sim sim(1);
    sim.psm.level = 100;
    sim.quiet(10ull * 1000 * 1000);
    sim.edges(sim.nowUs + 10ull * 1000 * 1000, HALF_50HZ_US);
    TEST_ASSERT_EQUAL_UINT32(0, sim.faults);
    TEST_ASSERT_TRUE(sim.psm.gate);
}

// One stray edge with no mains (the BlackPill sim gives one as PSM attaches its interrupt): asking for the pump afterwards is
// still no fault, and mains that comes later runs the pump.
void test_a_stray_edge_is_not_mains() {
    Sim sim(1);
    sim.quiet(5000ull * 1000);
    sim.psm.edge(sim.watchdog, Sim::ms(sim.nowUs)); // the stray edge, with the pump off
    sim.edgeSeen = true;
    sim.lastEdgeMs = Sim::ms(sim.nowUs);
    sim.quiet(sim.nowUs + 2000ull * 1000);
    sim.psm.level = 100;
    sim.quiet(sim.nowUs + 10ull * 1000 * 1000);
    TEST_ASSERT_EQUAL_UINT32(0, sim.faults);
    TEST_ASSERT_FALSE(sim.watchdog.mainsSeen());
    TEST_ASSERT_FALSE(sim.psm.gate);
    sim.edges(sim.nowUs + 1000ull * 1000, HALF_50HZ_US);
    TEST_ASSERT_EQUAL_UINT32(0, sim.faults);
    TEST_ASSERT_TRUE(sim.watchdog.mainsSeen());
    TEST_ASSERT_TRUE(sim.psm.gate);
}

// Two edges a half-cycle apart are mains; two seconds apart are not.
void test_mains_is_two_edges_within_the_timeout() {
    Watchdog apart;
    apart.edge(1000);
    apart.edge(3000);
    TEST_ASSERT_FALSE(apart.mainsSeen());
    Watchdog mains;
    mains.edge(1000);
    mains.edge(1000 + EDGE_TIMEOUT_MS);
    TEST_ASSERT_TRUE(mains.mainsSeen());
}

void test_gate_high_before_any_edge_is_cut() {
    Watchdog watchdog;
    const TickResult result = watchdog.tick(5000, true, false);
    TEST_ASSERT_TRUE(result.cutGate);
    TEST_ASSERT_TRUE(result.fault);
    TEST_ASSERT_FALSE(watchdog.trip().edgeSeen);
}

// ---- after a fault -------------------------------------------------------------------------------------------------

void test_edges_that_resume_after_a_fault_keep_the_gate_off() {
    Sim sim(2);
    sim.psm.level = 100;
    sim.edges(1000ull * 1000, HALF_50HZ_US);
    sim.quiet(sim.nowUs + 100ull * 1000);
    TEST_ASSERT_EQUAL_UINT32(1, sim.faults);
    sim.edges(sim.nowUs + 10ull * 1000 * 1000, HALF_50HZ_US); // DimmedPump still asks for 100
    TEST_ASSERT_FALSE(sim.psm.gate);
    TEST_ASSERT_EQUAL_UINT32(1, sim.faults);
    TEST_ASSERT_EQUAL_UINT32(1, sim.cuts);
    TEST_ASSERT_FALSE(sim.watchdog.lost());
    TEST_ASSERT_TRUE(sim.watchdog.latched());
}

void test_edges_that_resume_within_the_timeout_change_nothing() {
    Sim sim(2);
    sim.psm.level = 100;
    sim.edges(1000ull * 1000, HALF_50HZ_US);
    sim.quiet(sim.nowUs + 15ull * 1000); // one edge missing: the next comes 20 ms after the last, inside the timeout
    sim.edges(sim.nowUs + 1000ull * 1000, HALF_50HZ_US);
    TEST_ASSERT_EQUAL_UINT32(0, sim.faults);
    TEST_ASSERT_TRUE(sim.psm.gate);
}

void test_a_latched_gate_found_high_is_cut_again_without_a_new_fault() {
    Watchdog watchdog;
    watchdog.edge(1000);
    TEST_ASSERT_TRUE(watchdog.tick(1100, true, true).fault);
    watchdog.edge(1110);
    const TickResult again = watchdog.tick(1111, true, true); // edges are back, but the gate must stay off
    TEST_ASSERT_TRUE(again.cutGate);
    TEST_ASSERT_FALSE(again.fault);
}

// ---- the clock -----------------------------------------------------------------------------------------------------

void test_millis_wrap_during_edges_does_not_trip() {
    Sim sim(2, (static_cast<uint64_t>(UINT32_MAX) - 2000) * 1000); // 2 s before millis() wraps
    sim.psm.level = 100;
    sim.edges(sim.nowUs + 5ull * 1000 * 1000, HALF_50HZ_US);
    TEST_ASSERT_EQUAL_UINT32(0, sim.faults);
    TEST_ASSERT_TRUE(sim.psm.gate);
}

// An edge long ago must not look recent once the clock has come round: lost stays lost until the next edge.
void test_an_edge_from_long_ago_never_looks_recent() {
    Watchdog watchdog;
    watchdog.edge(990);
    watchdog.edge(1000);
    TEST_ASSERT_FALSE(watchdog.tick(1000 + EDGE_TIMEOUT_MS + 1, false, false).fault);
    TEST_ASSERT_TRUE(watchdog.lost());
    const uint32_t later = 1000 + 0x80000000u + 5; // the signed difference now reads as negative
    const TickResult result = watchdog.tick(later, false, true);
    TEST_ASSERT_TRUE(result.fault);
}

} // namespace

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_full_power_at_50hz_never_trips);
    RUN_TEST(test_every_power_at_50hz_and_60hz_never_trips);
    RUN_TEST(test_one_missing_edge_never_trips);
    RUN_TEST(test_timeout_lies_between_two_and_three_half_cycles_at_50hz);
    RUN_TEST(test_edges_stop_with_the_gate_high_cut_and_fault_within_the_bound);
    RUN_TEST(test_off_command_without_edges_is_still_cut);
    RUN_TEST(test_two_missing_edges_trip_at_50hz);
    RUN_TEST(test_edges_stop_at_part_power_fault_even_with_the_gate_low);
    RUN_TEST(test_edges_stop_with_the_pump_off_is_no_fault);
    RUN_TEST(test_pump_asked_to_run_after_the_edges_stopped_is_a_fault);
    RUN_TEST(test_boot_without_edges_asks_for_the_pump_without_a_fault);
    RUN_TEST(test_edges_that_start_after_boot_run_the_pump_normally);
    RUN_TEST(test_a_stray_edge_is_not_mains);
    RUN_TEST(test_mains_is_two_edges_within_the_timeout);
    RUN_TEST(test_gate_high_before_any_edge_is_cut);
    RUN_TEST(test_edges_that_resume_after_a_fault_keep_the_gate_off);
    RUN_TEST(test_edges_that_resume_within_the_timeout_change_nothing);
    RUN_TEST(test_a_latched_gate_found_high_is_cut_again_without_a_new_fault);
    RUN_TEST(test_millis_wrap_during_edges_does_not_trip);
    RUN_TEST(test_an_edge_from_long_ago_never_looks_recent);
    return UNITY_END();
}
