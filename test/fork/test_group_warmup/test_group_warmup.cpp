// Pins the boost warm-up of the group head (fork/display/GroupWarmup.h, #380): when it boosts and when it does not, that
// anything unusual hands the boiler straight back to the target, and that it learns a machine's heat need from a few
// cold starts on a two-mass model of a Gaggia Classic (aluminium boiler with its water, a brass group head).
#include <unity.h>

#include <GroupWarmup.h>

#include <cstdio>
#include <string>

using namespace group_warmup;

void setUp() {}
void tearDown() {}

namespace {

constexpr float TARGET = 101.0f; // raw boiler setpoint for 93 C shown
constexpr float RATE = 1.48f;    // the owner's autotune, C/s at full power

// Two lumped masses, in full-power seconds (heat capacity / heater power), so 1 / RATE for the boiler.
struct Plant {
    float cb = 1.0f / RATE;
    // Group and coupling fitted to the owner's first cold start (2026-12-24, #380): the boiler kept feeding the group about
    // 43 full-power seconds after it got back to the target, and that heat had mostly gone within 15 minutes.
    float cg = 1200.0f / 1360.0f; // group head, portafilter and mount
    float gbg = 5.0f / 1360.0f;   // boiler to group, per K
    float gga = 0.4f / 1360.0f;   // group to room
    float gba = 0.884f / 1360.0f;
    float ambient = 22.0f;
    float tb = 22.0f, tg = 22.0f;

    // A PID stand-in: proportional plus the loss feedforward, clamped to 0..1.
    float duty(float setpoint) const {
        float u = (setpoint - tb) * 0.5f + gba * (tb - ambient) + gbg * (tb - tg);
        return u < 0.0f ? 0.0f : (u > 1.0f ? 1.0f : u);
    }
    void step(float u, float dt) {
        const float db = (u - gba * (tb - ambient) - gbg * (tb - tg)) / cb;
        const float dg = (gbg * (tb - tg) - gga * (tg - ambient)) / cg;
        tb += db * dt;
        tg += dg * dt;
    }
    float groupSteady() const { return (gbg * TARGET + gga * ambient) / (gbg + gga); }
};

struct Run {
    float maxBoiler = 0.0f;
    float maxGroup = 0.0f;
    float groupWarmAtS = -1.0f;     // group within 1.5 C of its steady temperature, with the boiler at target
    float warmSeenAtS = -1.0f;      // when the warm-up said warm
    float groupWarmSaidAtS = -1.0f; // when groupState() first said warm
    float groupAtSaid = 0.0f;       // the plant's group then
    bool boosted = false;
    float boost = 0.0f; // the boost's setpoint
};

// One morning from cold: standby (target 0), then Brew.
Run morning(Warmup &w, Plant &p, bool enabled = true, uint32_t limitS = 3600, uint32_t shotAtS = 0) {
    Run r;
    uint32_t now = 0;
    w.update(now, p.tb, 0.0f, 0.0f, false, enabled);
    for (uint32_t s = 1; s <= limitS; s++) {
        now = s * 1000;
        const float u = p.duty(w.isBoosting() ? w.boostSetpoint() : TARGET);
        const bool idle = shotAtS == 0 || s < shotAtS || s >= shotAtS + 30;
        const float sp = w.update(now, p.tb, u, TARGET, idle, enabled);
        if (w.isBoosting()) {
            r.boosted = true;
            r.boost = w.boostSetpoint();
        }
        p.step(p.duty(sp), 1.0f);
        if (r.maxBoiler < p.tb)
            r.maxBoiler = p.tb;
        if (r.maxGroup < p.tg)
            r.maxGroup = p.tg;
        if (r.groupWarmAtS < 0 && p.tg > p.groupSteady() - 1.5f && p.tb < TARGET + 1.0f)
            r.groupWarmAtS = static_cast<float>(s);
        if (r.warmSeenAtS < 0 && w.isWarm())
            r.warmSeenAtS = static_cast<float>(s);
        if (r.groupWarmSaidAtS < 0 && w.groupState() == Warmup::Group::Warm) {
            r.groupWarmSaidAtS = static_cast<float>(s);
            r.groupAtSaid = p.tg;
        }
    }
    return r;
}

void test_ring_mean_then_trimmed_mean() {
    Ring r;
    TEST_ASSERT_FLOAT_WITHIN(1e-6, 7.0f, r.estimate(7.0f));
    r.add(1.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-6, 1.0f, r.estimate(7.0f)); // one value is used as it is
    r.add(2.0f);
    r.add(3.0f);
    r.add(4.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-6, 2.5f, r.estimate(0.0f));
    r.add(100.0f); // full: highest and lowest dropped
    TEST_ASSERT_FLOAT_WITHIN(1e-6, 3.0f, r.estimate(0.0f));
    r.add(5.0f); // the oldest (1) goes
    TEST_ASSERT_EQUAL(RING, r.n);
    TEST_ASSERT_FLOAT_WITHIN(1e-6, 4.0f, r.estimate(0.0f)); // 2,3,4,100,5 -> 3,4,5
}

void test_ring_round_trip_and_bad_values_dropped() {
    Ring r;
    r.add(1.10f);
    r.add(1.20f);
    const Ring back = Ring::decode(r.encode(), 0.5f, 2.0f);
    TEST_ASSERT_EQUAL(2, back.n);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.20f, back.v[1]);

    // Out of bounds, unreadable and empty input are dropped.
    TEST_ASSERT_EQUAL(1, Ring::decode("0.1,1.0,9", 0.5f, 2.0f).n);
    TEST_ASSERT_EQUAL(0, Ring::decode("x,1.0", 0.5f, 2.0f).n);
    TEST_ASSERT_EQUAL(0, Ring::decode("", 0.5f, 2.0f).n);
    TEST_ASSERT_EQUAL(0, Ring::decode("nan,inf", 0.5f, 2.0f).n);
    // A sample clamped to a bound survives its 3-decimal save; one clearly past it does not.
    TEST_ASSERT_EQUAL(2, Ring::decode("0.833,5.455", 1.0f / 1.2f, 6.0f / 1.1f).n);
    TEST_ASSERT_EQUAL(0, Ring::decode("0.831,5.457", 1.0f / 1.2f, 6.0f / 1.1f).n);

    // configure() bounds the saved samples by the boiler's rate: below the boiler alone (1 / RATE) is impossible.
    Warmup w;
    w.configure("0.1,1.0", RATE);
    TEST_ASSERT_EQUAL_STRING("1.000", w.learned().c_str());
}

void test_cold_start_boosts_and_hands_back() {
    Warmup w;
    w.configure("", RATE);
    Plant p;
    const Run r = morning(w, p);
    TEST_ASSERT_TRUE(r.boosted);
    TEST_ASSERT_TRUE(r.maxBoiler <= MAX_BOOST_C + 0.5f);
    TEST_ASSERT_TRUE(w.isWarm());
    TEST_ASSERT_TRUE(r.warmSeenAtS > 0);
    TEST_ASSERT_TRUE(w.takeLearned());
    TEST_ASSERT_FALSE(w.takeLearned());
    TEST_ASSERT_FALSE(w.learned().empty());
    // The steady duty it found is the plant's loss at the target.
    TEST_ASSERT_FLOAT_WITHIN(0.002f, p.gba * (TARGET - p.ambient) + p.gga * (p.groupSteady() - p.ambient), w.lastSteadyDuty());
}

void test_learning_shortens_the_warm_up_without_overheating_the_group() {
    Plant plain;
    Warmup off;
    off.configure("", RATE);
    const Run base = morning(off, plain, false);
    TEST_ASSERT_FALSE(base.boosted);

    std::string saved;
    Run r;
    for (int day = 0; day < 4; day++) {
        Warmup w;
        w.configure(saved, RATE);
        Plant p;
        r = morning(w, p);
        TEST_ASSERT_TRUE(r.boosted);
        TEST_ASSERT_TRUE(w.takeLearned());
        saved = w.learned();
        TEST_ASSERT_TRUE(r.maxBoiler <= MAX_BOOST_C + 0.5f);
        TEST_ASSERT_TRUE(r.maxGroup < p.groupSteady() + 1.0f); // the group never ends up hotter than it settles
        TEST_ASSERT_TRUE(r.warmSeenAtS > 0);
    }
    // From the second morning on the group is warm in well under two thirds of the time (15 to about 8 minutes here).
    TEST_ASSERT_TRUE(r.groupWarmAtS < 0.7f * base.groupWarmAtS);
    // "Warm" is said no more than 3 minutes before the group is within 1.5 C, and no more than 5 minutes after: the fit
    // needs three 2-minute buckets at the target, which on this quick group come after it is already warm.
    TEST_ASSERT_TRUE(r.warmSeenAtS > r.groupWarmAtS - 180.0f);
    TEST_ASSERT_TRUE(r.warmSeenAtS < r.groupWarmAtS + 300.0f);
}

void test_the_boost_scales_with_how_far_the_start_is_below_the_target() {
    // With the offset of this plant's group (it settles 16 C below the boiler), from a steady start at T0.
    const float offset = TARGET - Plant{}.groupSteady();
    float boosts[3] = {};
    const float starts[3] = {22.0f, 60.0f, 80.0f};
    for (int i = 0; i < 3; i++) {
        Warmup w;
        w.configure("1.000", RATE, offset); // a small need, so that only the coldest start reaches the cap
        Plant p;
        p.tb = p.tg = starts[i];
        const Run r = morning(w, p);
        TEST_ASSERT_TRUE(r.boosted);
        boosts[i] = r.boost;
    }
    TEST_ASSERT_TRUE(boosts[0] <= MAX_BOOST_C);
    TEST_ASSERT_TRUE(boosts[1] < boosts[0]);
    TEST_ASSERT_TRUE(boosts[2] < boosts[1]);
    TEST_ASSERT_TRUE(boosts[2] > TARGET);

    // A boiler more than 5 C below the target whose group is already at its steady temperature: no boost.
    Warmup w;
    w.configure("", RATE, offset);
    Plant p;
    p.tb = p.tg = TARGET - offset + 1.0f;
    TEST_ASSERT_FALSE(morning(w, p).boosted);
}

void test_a_later_offset_sets_the_boost_and_keeps_the_learned_samples() {
    // The controller sets the offset each cycle; a smaller one (a scaled offset at a lower target) asks for more rise.
    const float offset = TARGET - Plant{}.groupSteady();
    Warmup a;
    a.configure("1.000", RATE, offset);
    Warmup b;
    b.configure("1.000", RATE);
    b.setGroupOffset(offset);
    TEST_ASSERT_EQUAL_STRING("1.000", b.learned().c_str());
    Plant pa, pb; // from 60 C, so that the boost stays below the cap
    pa.tb = pa.tg = pb.tb = pb.tg = 60.0f;
    const Run ra = morning(a, pa);
    const Run rb = morning(b, pb);
    TEST_ASSERT_FLOAT_WITHIN(1e-4, ra.boost, rb.boost);
    Warmup c;
    c.configure("1.000", RATE);
    c.setGroupOffset(offset - 2.0f);
    Plant pc;
    pc.tb = pc.tg = 60.0f;
    const Run rc = morning(c, pc);
    TEST_ASSERT_TRUE(ra.boost < MAX_BOOST_C);
    TEST_ASSERT_TRUE(rc.boost > ra.boost);
}

void test_a_classic_profile_sets_the_first_guess_and_learning_wins() {
    TEST_ASSERT_EQUAL_FLOAT(2.4f, profileGuess("gaggia-classic").factor);
    TEST_ASSERT_EQUAL_FLOAT(2.3f, profileGuess("gaggia-classic-pro").factor);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, profileGuess("profitec-move-220v").factor);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, profileGuess("delonghi-dedica").factor);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, profileGuess("").factor);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, profileGuess(nullptr).factor);

    // Without an autotune the profile's rate sizes the boost, not the slow default.
    Warmup noTune;
    noTune.configure("", 0.0f, 0.0f, profileGuess("gaggia-classic").factor, profileGuess("gaggia-classic").rate);
    TEST_ASSERT_FLOAT_WITHIN(1e-4, 2.4f / 1.5f, noTune.heatNeed());
    Warmup unknown;
    unknown.configure("", RATE);
    TEST_ASSERT_FLOAT_WITHIN(1e-4, DEFAULT_C_FACTOR / RATE, unknown.heatNeed());
    Warmup classic;
    classic.configure("", RATE, 0.0f, profileGuess("gaggia-classic").factor);
    TEST_ASSERT_FLOAT_WITHIN(1e-4, 2.4f / RATE, classic.heatNeed());
    Warmup learned;
    learned.configure("1.900", RATE, 0.0f, profileGuess("gaggia-classic").factor);
    TEST_ASSERT_FLOAT_WITHIN(1e-3, 1.9f, learned.heatNeed());

    // On the fitted plant the Classic's guess already holds the boost: warm well before plain heating, no group overshoot.
    Plant plain;
    Warmup off;
    off.configure("", RATE);
    const Run base = morning(off, plain, false);
    Plant p;
    Warmup w;
    w.configure("", RATE, 0.0f, profileGuess("gaggia-classic").factor);
    const Run r = morning(w, p);
    TEST_ASSERT_TRUE(r.groupWarmAtS < 0.9f * base.groupWarmAtS);
    TEST_ASSERT_TRUE(r.maxGroup < p.groupSteady() + 1.0f);
}

// Mornings cut short by a shot 10 minutes in still teach, but only upwards and never past the quiet mornings' value.
void test_a_morning_cut_short_by_a_shot_raises_the_need_only() {
    float quiet = 0.0f;
    {
        Warmup w;
        w.configure("", RATE);
        for (int d = 0; d < 4; d++) {
            Plant p;
            morning(w, p);
            w.configure(w.learned(), RATE);
        }
        quiet = w.heatNeed();
    }
    Warmup w;
    w.configure("", RATE);
    float before = w.heatNeed();
    for (int d = 0; d < 5; d++) {
        Plant p;
        morning(w, p, true, 3600, 600);
        w.configure(w.learned(), RATE);
        TEST_ASSERT_TRUE(w.heatNeed() >= before - 1e-4f);
        TEST_ASSERT_TRUE(w.heatNeed() <= quiet + 1e-3f);
        before = w.heatNeed();
    }
    TEST_ASSERT_TRUE(w.heatNeed() > DEFAULT_C_FACTOR / RATE + 0.2f);

    // A full ring whose oldest sample is high: the bound would replace it and lower the estimate, so it is not kept.
    Warmup full;
    full.configure("1.900,1.900,1.900,1.300,1.300", RATE);
    const float fullBefore = full.heatNeed();
    Plant pf;
    morning(full, pf, true, 3600, 600);
    TEST_ASSERT_TRUE(full.heatNeed() >= fullBefore - 1e-4f);

    // Too high already: a short morning leaves it alone.
    Warmup high;
    high.configure("2.500", RATE);
    Plant p;
    morning(high, p, true, 3600, 600);
    TEST_ASSERT_FALSE(high.takeLearned());
    TEST_ASSERT_EQUAL_STRING("2.500", high.learned().c_str());
}

// The boost's time left counts down with the heat delivered and never exceeds the time limit.
void test_boost_seconds_left() {
    Warmup w;
    w.configure("", RATE);
    Plant p;
    w.update(0, p.tb, 0.0f, 0.0f, false, true);
    w.update(1000, p.tb, 0.0f, TARGET, true, true);
    TEST_ASSERT_TRUE(w.isBoosting());
    const uint32_t first = w.boostSecondsLeft(1000);
    TEST_ASSERT_TRUE(first > 0 && first <= MAX_BOOST_MS / 1000);
    for (uint32_t s = 2; s <= 31; s++)
        w.update(s * 1000, p.tb, 1.0f, TARGET, true, true);
    TEST_ASSERT_UINT32_WITHIN(2, first - 30, w.boostSecondsLeft(31000));
    Warmup off;
    TEST_ASSERT_EQUAL_UINT32(0, off.boostSecondsLeft(0));
    TEST_ASSERT_EQUAL(static_cast<int>(Warmup::Group::Unknown), static_cast<int>(off.groupState()));
    TEST_ASSERT_EQUAL(static_cast<int>(Warmup::Group::Warming), static_cast<int>(w.groupState()));
    Warmup whole;
    whole.configure("", RATE);
    Plant q;
    morning(whole, q);
    TEST_ASSERT_EQUAL(static_cast<int>(Warmup::Group::Warm), static_cast<int>(whole.groupState()));
}

// A warm-up run in pieces, each with its target and with or without a draw: cold water into the boiler, in K per second.
struct Watch {
    Warmup w;
    Plant p;
    uint32_t s = 0;
    bool knownThroughout = true; // the group never unknown, nor its countdown once the boost was over
    bool rose = false;           // the countdown went up
    uint32_t warmAtS = 0;

    explicit Watch(float start = 22.0f) {
        w.configure("", RATE, 101.0f - Plant().groupSteady());
        p.tb = p.tg = start;
        w.update(0, p.tb, 0.0f, 0.0f, false, true);
    }
    void run(uint32_t seconds, float target = TARGET, bool idle = true, float drawKps = 0.0f) {
        int32_t last = w.groupSecondsLeft();
        for (const uint32_t end = s + seconds; s < end;) {
            s++;
            const float sp = w.update(s * 1000, p.tb, p.duty(w.isBoosting() ? w.boostSetpoint() : target), target, idle, true);
            p.step(p.duty(sp), 1.0f);
            p.tb -= drawKps;
            const int32_t left = w.groupSecondsLeft();
            if (w.groupState() == Warmup::Group::Unknown || (left < 0 && !w.isBoosting()) || w.groupTempC() < 0.0f)
                knownThroughout = false;
            if (last >= 0 && left > last)
                rose = true;
            last = left;
            if (warmAtS == 0 && w.groupState() == Warmup::Group::Warm)
                warmAtS = s;
        }
    }
    // Until shots are free and the group still warms.
    void toSettle() {
        while (s < 3600 && w.getPhase() != Phase::Settle)
            run(1);
        run(10);
    }
};

// A flush or a shot in the warm-up ends what it teaches, not the estimate: the countdown goes on and the group counts
// as warm about when it would have.
void test_the_countdown_goes_on_through_a_flush_and_a_shot() {
    Watch quiet;
    quiet.toSettle();
    quiet.run(1200);
    TEST_ASSERT_TRUE(quiet.warmAtS > 0);
    struct Draw {
        uint32_t seconds;
        float kps;
    };
    for (const Draw d : {Draw{5, 1.0f}, Draw{30, 0.4f}}) {
        Watch v;
        v.toSettle();
        TEST_ASSERT_EQUAL(static_cast<int>(Warmup::Group::Warming), static_cast<int>(v.w.groupState()));
        const int32_t before = v.w.groupSecondsLeft();
        TEST_ASSERT_TRUE(before > 60);
        // A shot's phases can have a temperature of their own: not a new brew temperature.
        v.run(d.seconds, TARGET - 3.0f, false, d.kps);
        TEST_ASSERT_EQUAL(static_cast<int>(Phase::Done), static_cast<int>(v.w.getPhase()));
        TEST_ASSERT_EQUAL(static_cast<int>(Warmup::Group::Warming), static_cast<int>(v.w.groupState()));
        TEST_ASSERT_INT32_WITHIN(5, before - static_cast<int32_t>(d.seconds), v.w.groupSecondsLeft());
        v.run(1200);
        TEST_ASSERT_TRUE(v.knownThroughout);
        TEST_ASSERT_FALSE(v.rose);
        TEST_ASSERT_UINT32_WITHIN(45, quiet.warmAtS, v.warmAtS);
        TEST_ASSERT_EQUAL_INT32(0, v.w.groupSecondsLeft());
        TEST_ASSERT_FALSE(v.w.isWarm()); // the duty fit has stopped, as before
    }
}

// A drink with another temperature picked after the warm-up: a hotter one has the group warming again, with a new
// countdown, a cooler one finds it warm. Shots are not held and nothing boosts.
void test_a_new_target_after_the_warm_up_is_followed() {
    // From cold with a boost, and from hot, where only the duty fit says warm.
    for (const float start : {22.0f, TARGET - 3.0f}) {
        Watch v(start);
        v.run(2700);
        TEST_ASSERT_TRUE(v.w.isWarm());
        TEST_ASSERT_EQUAL(static_cast<int>(Warmup::Group::Warm), static_cast<int>(v.w.groupState()));
        v.run(1, TARGET + 5.0f);
        TEST_ASSERT_EQUAL(static_cast<int>(Warmup::Group::Warming), static_cast<int>(v.w.groupState()));
        const int32_t left = v.w.groupSecondsLeft();
        TEST_ASSERT_TRUE(left > 60 && left < 600);
        TEST_ASSERT_FALSE(v.w.isBoosting());
        TEST_ASSERT_FALSE(v.w.holdsBrew(v.s * 1000));
        const uint32_t from = v.s;
        v.warmAtS = 0;
        v.rose = false;
        v.run(900, TARGET + 5.0f);
        TEST_ASSERT_FALSE(v.rose);
        TEST_ASSERT_UINT32_WITHIN(30, from + static_cast<uint32_t>(left), v.warmAtS);
        v.run(1, TARGET - 5.0f);
        TEST_ASSERT_EQUAL(static_cast<int>(Warmup::Group::Warm), static_cast<int>(v.w.groupState()));
        TEST_ASSERT_EQUAL_INT32(0, v.w.groupSecondsLeft());
        TEST_ASSERT_FALSE(v.w.holdsBrew(v.s * 1000));
    }
    // Picked after a flush cut the warm-up short, too.
    Watch f;
    f.toSettle();
    f.run(5, TARGET, false, 1.0f);
    f.run(1);
    const int32_t before = f.w.groupSecondsLeft();
    f.run(1, TARGET + 4.0f);
    TEST_ASSERT_TRUE(f.w.groupSecondsLeft() > before);
}

// Steam in the warm-up: its target is not the brew temperature, the estimate goes on, and the group is not called warm
// while shots are held.
void test_the_estimate_goes_on_through_steam() {
    Watch v;
    v.run(60);
    TEST_ASSERT_TRUE(v.w.isBoosting());
    v.run(180, 155.0f, false);
    TEST_ASSERT_EQUAL(static_cast<int>(Warmup::Group::Warming), static_cast<int>(v.w.groupState()));
    v.run(1800);
    TEST_ASSERT_TRUE(v.knownThroughout);
    TEST_ASSERT_EQUAL(static_cast<int>(Warmup::Group::Warm), static_cast<int>(v.w.groupState()));

    // A bad reading pauses it; the setting off and standby end it.
    const float est = v.w.groupTempC();
    v.w.update(++v.s * 1000, 0.0f, 0.0f, TARGET, true, true);
    TEST_ASSERT_EQUAL_FLOAT(est, v.w.groupTempC());
    v.w.update(++v.s * 1000, std::nanf(""), 0.0f, TARGET, true, true);
    TEST_ASSERT_EQUAL_FLOAT(est, v.w.groupTempC());
    TEST_ASSERT_EQUAL(static_cast<int>(Warmup::Group::Warm), static_cast<int>(v.w.groupState()));
    v.w.update(++v.s * 1000, TARGET, 0.0f, TARGET, true, false);
    TEST_ASSERT_EQUAL(static_cast<int>(Warmup::Group::Unknown), static_cast<int>(v.w.groupState()));
    TEST_ASSERT_EQUAL_INT32(GROUP_LEFT_UNKNOWN, v.w.groupSecondsLeft());

    Watch z;
    z.toSettle();
    z.w.update(++z.s * 1000, TARGET, 0.0f, 0.0f, false, true);
    TEST_ASSERT_EQUAL(static_cast<int>(Warmup::Group::Unknown), static_cast<int>(z.w.groupState()));
    TEST_ASSERT_EQUAL_FLOAT(GROUP_TEMP_UNKNOWN, z.w.groupTempC());
}

// The UIs hear "warm" from the estimate, never after the duty fit and minutes before it on the group it was fitted to,
// with the plant's group within a few degrees of steady: on a cold start and on a start half warm, the first morning
// and once learned, with the group's heat capacity off by a quarter either way.
void test_the_group_is_called_warm_soon_and_close() {
    const float offset = 101.0f - Plant().groupSteady();
    for (const float slow : {0.75f, 1.0f, 1.25f}) {
        for (const float start : {22.0f, 65.0f}) {
            Warmup w;
            w.configure("", RATE, offset);
            for (int day = 0; day < 4; day++) {
                Plant p;
                p.cg *= slow;
                p.tb = start;
                p.tg = start + (start > 22.0f ? 1.5f : 0.0f);
                const Run r = morning(w, p);
                TEST_ASSERT_TRUE(r.boosted);
                TEST_ASSERT_TRUE(r.groupWarmSaidAtS > 0);
                TEST_ASSERT_TRUE(r.groupWarmSaidAtS <= r.warmSeenAtS);
                TEST_ASSERT_TRUE(r.groupAtSaid > p.groupSteady() - 4.0f);
                if (slow == 1.0f)
                    TEST_ASSERT_TRUE(r.groupAtSaid > p.groupSteady() - 3.0f && r.groupWarmSaidAtS < r.warmSeenAtS - 120.0f);
            }
        }
    }
}

// The time left until warm: unknown while boosting, then a count that never goes up, ends at 0 when warm, and on the
// fitted plant starts within 2 minutes of the real time; with the group a quarter heavier or lighter, within 3.
void test_group_seconds_left_counts_down() {
    float worstEst = 0.0f; // the estimate against the plant's group, once shots are free
    for (const float heavy : {0.75f, 1.0f, 1.25f}) {
        for (const char *learned : {"", "1.800"}) {
            Warmup w;
            w.configure(learned, RATE, 101.0f - Plant().groupSteady());
            Plant p;
            p.cg *= heavy;
            w.update(0, p.tb, 0.0f, 0.0f, false, true);
            int32_t last = -1, first = -1;
            uint32_t firstAt = 0, warmAt = 0;
            bool rose = false, knownInBoost = false;
            TEST_ASSERT_EQUAL_FLOAT(GROUP_TEMP_UNKNOWN, w.groupTempC());
            for (uint32_t s = 1; s <= 3600 && warmAt == 0; s++) {
                const float sp =
                    w.update(s * 1000, p.tb, p.duty(w.isBoosting() ? w.boostSetpoint() : TARGET), TARGET, true, true);
                p.step(p.duty(sp), 1.0f);
                const int32_t left = w.groupSecondsLeft();
                const float est = w.groupTempC();
                if (w.groupState() == Warmup::Group::Warming) {
                    TEST_ASSERT_TRUE(est > 0.0f);
                    if (!w.holdsBrew(s * 1000) && std::fabs(est - p.tg) > worstEst)
                        worstEst = std::fabs(est - p.tg);
                }
                if (w.isBoosting() && left != GROUP_LEFT_UNKNOWN)
                    knownInBoost = true;
                if (left >= 0 && last >= 0 && left > last)
                    rose = true;
                TEST_ASSERT_TRUE(left != 0 || w.groupState() == Warmup::Group::Warm);
                if (left >= 0 && first < 0) {
                    first = left;
                    firstAt = s;
                }
                if (left >= 0)
                    last = left;
                if (w.groupState() == Warmup::Group::Warm)
                    warmAt = s;
            }
            TEST_ASSERT_FALSE(knownInBoost);
            TEST_ASSERT_FALSE(rose);
            TEST_ASSERT_TRUE(warmAt > 0 && first >= 0);
            TEST_ASSERT_EQUAL_INT32(0, w.groupSecondsLeft());
            const float off = std::fabs(static_cast<float>(first) - static_cast<float>(warmAt - firstAt));
            TEST_ASSERT_TRUE(off < (heavy == 1.0f ? 120.0f : 180.0f));
        }
    }
    TEST_ASSERT_TRUE(worstEst < 9.0f); // 8.1 C at worst, on the heaviest group: a rough guide, not a reading
    // A hotter brew temperature picked in the coast estimates the count afresh; it is never 0 before warm.
    Warmup r;
    r.configure("", RATE, 101.0f - Plant().groupSteady());
    Plant q;
    r.update(0, q.tb, 0.0f, 0.0f, false, true);
    float target = TARGET;
    int32_t beforeRaise = -1, afterRaise = -1;
    uint32_t s = 1;
    for (; s <= 3600 && r.groupState() != Warmup::Group::Warm; s++) {
        if (target == TARGET && r.getPhase() == Phase::Coast && r.groupSecondsLeft() > 0) {
            beforeRaise = r.groupSecondsLeft();
            target = TARGET + 4.0f;
        }
        const float sp = r.update(s * 1000, q.tb, q.duty(r.isBoosting() ? r.boostSetpoint() : target), target, true, true);
        q.step(q.duty(sp), 1.0f);
        if (target != TARGET && afterRaise < 0 && r.groupSecondsLeft() >= 0)
            afterRaise = r.groupSecondsLeft();
        TEST_ASSERT_TRUE(r.groupSecondsLeft() != 0 || r.groupState() == Warmup::Group::Warm);
    }
    TEST_ASSERT_TRUE(beforeRaise > 0 && afterRaise > beforeRaise);
    TEST_ASSERT_EQUAL(static_cast<int>(Warmup::Group::Warm), static_cast<int>(r.groupState()));
    // Warm for one target is not warm for a hotter one picked before the warm-up ends.
    TEST_ASSERT_EQUAL(static_cast<int>(Phase::Settle), static_cast<int>(r.getPhase()));
    r.update(s * 1000, q.tb, q.duty(target + 4.0f), target + 4.0f, true, true);
    TEST_ASSERT_EQUAL(static_cast<int>(Warmup::Group::Warming), static_cast<int>(r.groupState()));
    TEST_ASSERT_TRUE(r.groupSecondsLeft() > 0);

    Warmup off;
    TEST_ASSERT_EQUAL_INT32(GROUP_LEFT_UNKNOWN, off.groupSecondsLeft());
}

void test_warm_start_does_not_boost() {
    Warmup w;
    w.configure("", RATE);
    Plant p;
    p.tb = TARGET - 3.0f;
    p.tg = 80.0f;
    // While it watches a start with no boost, the group may well be warm: the UIs must not call it warming.
    Warmup early;
    early.configure("", RATE);
    early.update(0, p.tb, 0.0f, 0.0f, false, true);
    early.update(1000, p.tb, 0.1f, TARGET, true, true);
    TEST_ASSERT_EQUAL(static_cast<int>(Phase::Settle), static_cast<int>(early.getPhase()));
    TEST_ASSERT_EQUAL(static_cast<int>(Warmup::Group::Unknown), static_cast<int>(early.groupState()));
    const Run r = morning(w, p);
    TEST_ASSERT_FALSE(r.boosted);
    TEST_ASSERT_TRUE(w.isWarm());
}

void test_a_shot_during_the_boost_hands_back_at_once() {
    Warmup w;
    w.configure("", RATE);
    w.update(0, 22.0f, 0.0f, 0.0f, false, true);
    TEST_ASSERT_EQUAL_FLOAT(MAX_BOOST_C, w.update(1000, 22.0f, 1.0f, TARGET, true, true));
    TEST_ASSERT_EQUAL_FLOAT(TARGET, w.update(2000, 40.0f, 1.0f, TARGET, false, true));
    TEST_ASSERT_EQUAL(static_cast<int>(Phase::Done), static_cast<int>(w.getPhase()));
    // and stays handed back after the shot
    TEST_ASSERT_EQUAL_FLOAT(TARGET, w.update(3000, 40.0f, 1.0f, TARGET, true, true));
    TEST_ASSERT_FALSE(w.isWarm());
    TEST_ASSERT_FALSE(w.takeLearned());
}

// Another profile picked during the warm-up changes the brew temperature: the boost goes on for the new target, shots
// stay held until the boiler is down at it, and that morning teaches nothing.
void test_a_new_target_keeps_the_boost_and_the_hold() {
    Warmup w;
    w.configure("", RATE, 6.0f);
    w.update(0, 22.0f, 0.0f, 0.0f, false, true);
    TEST_ASSERT_EQUAL_FLOAT(MAX_BOOST_C, w.update(1000, 22.0f, 1.0f, TARGET, true, true));
    TEST_ASSERT_TRUE(w.update(2000, 55.0f, 1.0f, TARGET - 10.0f, true, true) > TARGET + 10.0f);
    TEST_ASSERT_TRUE(w.isBoosting());
    TEST_ASSERT_TRUE(w.holdsBrew(2000));
    TEST_ASSERT_EQUAL(static_cast<int>(Warmup::Group::Warming), static_cast<int>(w.groupState()));

    Warmup m;
    m.configure("", RATE, 101.0f - Plant().groupSteady());
    Plant p;
    m.update(0, p.tb, 0.0f, 0.0f, false, true);
    bool heldAtNewTarget = true;
    for (uint32_t s = 1; s <= 3600; s++) {
        const float target = s < 30 ? TARGET : TARGET - 5.0f;
        const float sp = m.update(s * 1000, p.tb, p.duty(m.isBoosting() ? m.boostSetpoint() : target), target, true, true);
        if (s >= 30 && !m.holdsBrew(s * 1000) && p.tb > target + LANDED_MARGIN_C + 0.1f)
            heldAtNewTarget = false;
        p.step(p.duty(sp), 1.0f);
    }
    TEST_ASSERT_TRUE(heldAtNewTarget);
    TEST_ASSERT_TRUE(m.isWarm());
    TEST_ASSERT_FALSE(m.takeLearned());

    // A lower target picked once the boiler has landed holds shots again until it is down at the new one.
    Warmup l;
    l.configure("", RATE, 101.0f - Plant().groupSteady());
    Plant q;
    l.update(0, q.tb, 0.0f, 0.0f, false, true);
    float target = TARGET;
    bool lowered = false, heldAfterLowering = true;
    for (uint32_t s = 1; s <= 3600; s++) {
        if (!lowered && l.getPhase() == Phase::Settle) {
            lowered = true;
            target = TARGET - 5.0f;
        }
        const float sp = l.update(s * 1000, q.tb, q.duty(l.isBoosting() ? l.boostSetpoint() : target), target, true, true);
        if (lowered && !l.holdsBrew(s * 1000) && q.tb > target + LANDED_MARGIN_C + 0.1f)
            heldAfterLowering = false;
        q.step(q.duty(sp), 1.0f);
    }
    TEST_ASSERT_TRUE(lowered);
    TEST_ASSERT_TRUE(heldAfterLowering);
    TEST_ASSERT_FALSE(l.holdsBrew(3600 * 1000));

    // Without a boost there is nothing to hold: a cooler profile on a hot start is plain heating.
    Warmup h;
    h.configure("", RATE, 6.0f);
    h.update(0, TARGET, 0.0f, 0.0f, false, true);
    h.update(1000, TARGET, 0.03f, TARGET, true, true);
    TEST_ASSERT_EQUAL(static_cast<int>(Phase::Settle), static_cast<int>(h.getPhase()));
    h.update(2000, TARGET, 0.03f, TARGET - 5.0f, true, true);
    TEST_ASSERT_FALSE(h.holdsBrew(2000));
}

// A boost cut short by a cool tool's profile (the calibrations, tube fill): its run starts mid-boost or in the coast, on a
// hot boiler too, while a shot at brewing temperature still waits. A flush waits until the boiler is cool.
void test_a_cool_run_is_not_held() {
    const float cool = 30.4f; // 30 C shown, raw
    Warmup w;
    w.configure("", RATE, 6.0f);
    w.update(0, 22.0f, 0.0f, 0.0f, false, true);
    w.update(1000, 22.0f, 1.0f, TARGET, true, true);
    w.update(2000, 25.0f, 1.0f, TARGET, true, true);
    TEST_ASSERT_TRUE(w.isBoosting());
    TEST_ASSERT_TRUE(w.holdsBrew(2000)); // brewing target, cool boiler: held
    w.update(3000, 32.6f, 1.0f, cool, true, true);
    TEST_ASSERT_FALSE(w.holdsBrew(3000));
    w.update(4000, 32.6f, 0.0f, cool, true, true);
    TEST_ASSERT_FALSE(w.holdsBrew(4000));
    TEST_ASSERT_FALSE(w.holdsFlush(4000));

    // A boosted boiler, hot: a cool profile picked in the coast.
    Warmup h;
    h.configure("", RATE, 6.0f);
    Plant p;
    h.update(0, p.tb, 0.0f, 0.0f, false, true);
    uint32_t s = 1;
    for (; s <= 600 && (h.isBoosting() || p.tb < TARGET + 10.0f); s++) {
        const float sp = h.update(s * 1000, p.tb, p.duty(h.isBoosting() ? h.boostSetpoint() : TARGET), TARGET, true, true);
        p.step(p.duty(sp), 1.0f);
    }
    TEST_ASSERT_TRUE(p.tb > COOL_RUN_C);
    TEST_ASSERT_EQUAL_FLOAT(cool, h.update(s * 1000, p.tb, 0.0f, cool, true, true)); // the boost ends
    TEST_ASSERT_FALSE(h.holdsBrew(s * 1000));
    TEST_ASSERT_TRUE(h.holdsFlush(s * 1000));

    // By way of standby, as the tube fill runs (#606). It does not free the shots that wait for the boiler.
    s++;
    h.update(s * 1000, p.tb, 0.0f, 0.0f, false, true);
    s++;
    TEST_ASSERT_EQUAL_FLOAT(cool, h.update(s * 1000, p.tb, 0.0f, cool, true, true));
    TEST_ASSERT_FALSE(h.holdsBrew(s * 1000));
    s++;
    h.update(s * 1000, p.tb, 0.0f, TARGET, true, true);
    TEST_ASSERT_TRUE(h.holdsBrew(s * 1000));
}

void test_bad_reading_or_switch_off_hands_back() {
    Warmup w;
    w.update(3000, 22.0f, 0.0f, 0.0f, false, true);
    TEST_ASSERT_EQUAL_FLOAT(MAX_BOOST_C, w.update(4000, 22.0f, 1.0f, TARGET, true, true));
    TEST_ASSERT_EQUAL_FLOAT(TARGET, w.update(5000, 0.0f, 1.0f, TARGET, true, true));

    w.update(6000, 22.0f, 0.0f, 0.0f, false, true);
    TEST_ASSERT_EQUAL_FLOAT(MAX_BOOST_C, w.update(7000, 22.0f, 1.0f, TARGET, true, true));
    TEST_ASSERT_EQUAL_FLOAT(TARGET, w.update(8000, 30.0f, 1.0f, TARGET, true, false));

    w.update(9000, 22.0f, 0.0f, 0.0f, false, true);
    TEST_ASSERT_EQUAL_FLOAT(MAX_BOOST_C, w.update(10000, 22.0f, 1.0f, TARGET, true, true));
    TEST_ASSERT_EQUAL_FLOAT(TARGET, w.update(11000, std::nanf(""), 1.0f, TARGET, true, true)); // NaN is a bad reading
}

void test_only_a_start_from_standby_boosts() {
    Warmup w;
    w.configure("", RATE);
    w.update(0, 95.0f, 0.0f, 0.0f, false, true);
    w.update(1000, 95.0f, 0.0f, TARGET, true, true); // warm start: watches only
    // A steam session and back: 145 -> 101, no standby in between, boiler cooled meanwhile.
    w.update(2000, 140.0f, 0.0f, 150.0f, false, true);
    TEST_ASSERT_EQUAL_FLOAT(TARGET, w.update(3000, 60.0f, 0.0f, TARGET, true, true));
    TEST_ASSERT_FALSE(w.isBoosting());
}

void test_a_start_waits_for_the_boiler_fill_at_power_on() {
    // Power-on straight into Brew: the Boiler Fill plugin runs the pump for a few seconds as the first readings arrive.
    Warmup w;
    w.configure("", RATE);
    TEST_ASSERT_EQUAL_FLOAT(TARGET, w.update(0, 0.0f, 0.0f, TARGET, false, true)); // no reading yet
    TEST_ASSERT_EQUAL_FLOAT(TARGET, w.update(1000, 22.0f, 0.0f, TARGET, false, true));
    TEST_ASSERT_EQUAL_FLOAT(TARGET, w.update(2000, 22.0f, 0.0f, TARGET, false, true));
    TEST_ASSERT_TRUE(w.update(3000, 22.0f, 0.0f, TARGET, true, true) > TARGET + 1.0f);
    TEST_ASSERT_TRUE(w.isBoosting());

    // Still busy after the wait: plain heating.
    Warmup v;
    v.configure("", RATE);
    v.update(0, 22.0f, 0.0f, TARGET, false, true);
    v.update(START_WAIT_MS, 22.0f, 0.0f, TARGET, false, true);
    TEST_ASSERT_EQUAL_FLOAT(TARGET, v.update(START_WAIT_MS + 1000, 22.0f, 0.0f, TARGET, true, true));
    TEST_ASSERT_FALSE(v.isBoosting());

    // Started in another mode (Water), then Brew while waiting: no boost.
    Warmup u;
    u.configure("", RATE);
    u.update(0, 22.0f, 0.0f, 0.0f, false, true);
    u.update(1000, 22.0f, 0.0f, 90.0f, false, true);
    TEST_ASSERT_EQUAL_FLOAT(TARGET, u.update(2000, 22.0f, 0.0f, TARGET, true, true));
    TEST_ASSERT_FALSE(u.isBoosting());
}

void test_shots_wait_until_the_boiler_is_back_at_the_target() {
    Warmup w;
    w.configure("", RATE);
    Plant p;
    w.update(0, p.tb, 0.0f, 0.0f, false, true);
    TEST_ASSERT_FALSE(w.holdsBrew(0)); // standby
    bool held = false, freed = false;
    for (uint32_t s = 1; s <= 1800 && !freed; s++) {
        const uint32_t now = s * 1000;
        const float sp = w.update(now, p.tb, p.duty(w.isBoosting() ? w.boostSetpoint() : TARGET), TARGET, true, true);
        p.step(p.duty(sp), 1.0f);
        if (w.holdsBrew(now)) {
            held = true;
            TEST_ASSERT_TRUE(w.getPhase() == Phase::Boost || w.getPhase() == Phase::Coast);
        } else if (held) {
            freed = true;
            TEST_ASSERT_TRUE(p.tb <= TARGET + LANDED_MARGIN_C + 0.5f); // back at the target, not above it
        }
    }
    TEST_ASSERT_TRUE(held);
    TEST_ASSERT_TRUE(freed);

    // A coast that never lands (a stuck reading) frees shots after MAX_COAST_HOLD_MS.
    Warmup v;
    v.configure("", RATE);
    v.update(0, 22.0f, 0.0f, 0.0f, false, true);
    v.update(1000, 22.0f, 1.0f, TARGET, true, true); // the start, cold
    uint32_t s = 2;
    while (v.update(s * 1000, 120.0f, 1.0f, TARGET, true, true) > TARGET)
        s++;
    const uint32_t coastMs = s * 1000;
    v.update(coastMs + 1000, 120.0f, 0.0f, TARGET, true, true);
    TEST_ASSERT_TRUE(v.holdsBrew(coastMs + 1000));
    v.update(coastMs + MAX_COAST_HOLD_MS, 120.0f, 0.0f, TARGET, true, true);
    TEST_ASSERT_EQUAL(static_cast<int>(Phase::Coast), static_cast<int>(v.getPhase()));
    TEST_ASSERT_FALSE(v.holdsBrew(coastMs + MAX_COAST_HOLD_MS));

    // A boost cut short by the setting turned off still holds until the boiler is down at the target.
    Warmup u;
    u.configure("", RATE);
    u.update(0, 22.0f, 0.0f, 0.0f, false, true);
    u.update(1000, 22.0f, 1.0f, TARGET, true, true);
    u.update(2000, 120.0f, 1.0f, TARGET, true, true);
    TEST_ASSERT_TRUE(u.isBoosting());
    TEST_ASSERT_EQUAL_FLOAT(TARGET, u.update(3000, 120.0f, 0.0f, TARGET, true, false));
    TEST_ASSERT_FALSE(u.isBoosting());
    TEST_ASSERT_TRUE(u.holdsBrew(3000));
    u.update(60000, TARGET + 3.0f, 0.0f, TARGET, true, false);
    TEST_ASSERT_TRUE(u.holdsBrew(60000));
    u.update(61000, TARGET, 0.0f, TARGET, true, false);
    TEST_ASSERT_FALSE(u.holdsBrew(61000));
}

void test_a_trip_to_steam_or_water_holds_until_brew_temperature() {
    Warmup w;
    w.configure("", RATE);
    w.update(0, 22.0f, 0.0f, 0.0f, false, true);
    w.update(1000, 22.0f, 1.0f, TARGET, true, true);
    w.update(2000, 120.0f, 1.0f, TARGET, true, true);
    TEST_ASSERT_TRUE(w.isBoosting());
    w.update(3000, 120.0f, 0.0f, 150.0f, false, true); // Steam: the boiler is below the steam target
    TEST_ASSERT_TRUE(w.holdsBrew(3000));
    w.update(4000, 115.0f, 0.0f, TARGET, true, true); // back in Brew, still too hot
    TEST_ASSERT_TRUE(w.holdsBrew(4000));
    w.update(5000, TARGET, 0.0f, TARGET, true, true);
    TEST_ASSERT_FALSE(w.holdsBrew(5000));

    // Hot water from the wand during the coast: Water's lower target does not keep shots held once back in Brew.
    Warmup v;
    v.configure("", RATE);
    v.update(0, 22.0f, 0.0f, 0.0f, false, true);
    v.update(1000, 22.0f, 1.0f, TARGET, true, true);
    v.update(2000, 120.0f, 1.0f, TARGET, true, true);
    v.update(3000, 110.0f, 0.0f, 85.0f, false, true);
    TEST_ASSERT_TRUE(v.holdsBrew(3000));
    v.update(4000, TARGET, 0.0f, TARGET, true, true);
    TEST_ASSERT_FALSE(v.holdsBrew(4000));
}

void test_no_learned_need_holds_shots_for_long() {
    // The largest need the bounds allow, on the fitted plant: the boost ends by its time limit, and shots wait for at most
    // that and the coast back down, about 10 minutes, never a quarter of an hour at 130 C.
    char learned[16];
    std::snprintf(learned, sizeof learned, "%.3f", MAX_C_FACTOR / RATE - 0.001f);
    Warmup w;
    w.configure(learned, RATE);
    Plant p;
    w.update(0, p.tb, 0.0f, 0.0f, false, true);
    uint32_t boostEnd = 0, holdEnd = 0;
    for (uint32_t s = 1; s <= 3600; s++) {
        const uint32_t now = s * 1000;
        const float sp = w.update(now, p.tb, p.duty(w.isBoosting() ? w.boostSetpoint() : TARGET), TARGET, true, true);
        p.step(p.duty(sp), 1.0f);
        if (boostEnd == 0 && !w.isBoosting() && s > 1)
            boostEnd = now;
        if (holdEnd == 0 && s > 1 && !w.holdsBrew(now))
            holdEnd = now;
    }
    TEST_ASSERT_TRUE(boostEnd <= MAX_BOOST_MS + 2000);
    TEST_ASSERT_TRUE(holdEnd > 0);
    TEST_ASSERT_TRUE(holdEnd <= 10 * 60000UL);
    // It learns from that boost too, so the need comes down on the next morning.
    TEST_ASSERT_TRUE(w.takeLearned());
    TEST_ASSERT_TRUE(w.heatNeed() < MAX_C_FACTOR / RATE - 0.01f);
}

void test_boost_ends_after_its_time_limit() {
    // A heater that never heats: the stored heat never arrives, the boost still ends.
    Warmup w;
    w.configure("", RATE);
    w.update(0, 22.0f, 0.0f, 0.0f, false, true);
    uint32_t s = 1;
    for (; s < MAX_BOOST_MS / 1000 + 5; s++) {
        if (w.update(s * 1000, 22.0f, 0.0f, TARGET, true, true) != MAX_BOOST_C)
            break;
    }
    TEST_ASSERT_TRUE(s * 1000 >= MAX_BOOST_MS);
    TEST_ASSERT_TRUE(s * 1000 <= MAX_BOOST_MS + 2000);
    TEST_ASSERT_FALSE(w.isBoosting());
}

void test_disabled_passes_the_target_through() {
    Warmup w;
    w.configure("", RATE);
    w.update(0, 22.0f, 0.0f, 0.0f, false, false);
    TEST_ASSERT_EQUAL_FLOAT(TARGET, w.update(1000, 22.0f, 1.0f, TARGET, true, false));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, w.update(2000, 22.0f, 0.0f, 0.0f, false, false));
}

} // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_ring_mean_then_trimmed_mean);
    RUN_TEST(test_ring_round_trip_and_bad_values_dropped);
    RUN_TEST(test_cold_start_boosts_and_hands_back);
    RUN_TEST(test_learning_shortens_the_warm_up_without_overheating_the_group);
    RUN_TEST(test_the_boost_scales_with_how_far_the_start_is_below_the_target);
    RUN_TEST(test_a_later_offset_sets_the_boost_and_keeps_the_learned_samples);
    RUN_TEST(test_a_classic_profile_sets_the_first_guess_and_learning_wins);
    RUN_TEST(test_a_morning_cut_short_by_a_shot_raises_the_need_only);
    RUN_TEST(test_boost_seconds_left);
    RUN_TEST(test_the_group_is_called_warm_soon_and_close);
    RUN_TEST(test_group_seconds_left_counts_down);
    RUN_TEST(test_the_countdown_goes_on_through_a_flush_and_a_shot);
    RUN_TEST(test_a_new_target_after_the_warm_up_is_followed);
    RUN_TEST(test_the_estimate_goes_on_through_steam);
    RUN_TEST(test_warm_start_does_not_boost);
    RUN_TEST(test_a_shot_during_the_boost_hands_back_at_once);
    RUN_TEST(test_a_new_target_keeps_the_boost_and_the_hold);
    RUN_TEST(test_a_cool_run_is_not_held);
    RUN_TEST(test_bad_reading_or_switch_off_hands_back);
    RUN_TEST(test_only_a_start_from_standby_boosts);
    RUN_TEST(test_a_start_waits_for_the_boiler_fill_at_power_on);
    RUN_TEST(test_shots_wait_until_the_boiler_is_back_at_the_target);
    RUN_TEST(test_a_trip_to_steam_or_water_holds_until_brew_temperature);
    RUN_TEST(test_no_learned_need_holds_shots_for_long);
    RUN_TEST(test_boost_ends_after_its_time_limit);
    RUN_TEST(test_disabled_passes_the_target_through);
    return UNITY_END();
}
