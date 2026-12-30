#ifndef GROUP_WARMUP_H
#define GROUP_WARMUP_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

// Boost warm-up of the group head (#380, ADR 50). The boiler reaches brew temperature in minutes; the brass group head
// behind it takes 15 to 20. On a start below the target the boiler is held above it until the heater has delivered the
// heat this machine needs, then handed back to the PID at the target. The boiler coasts down, and its extra heat flows into the
// group.
//
// How far above: assuming the machine starts in a steady state, boiler and group both at T0, the boiler's heat above the
// target, Cb * (boost - target), should cover what the rest of the machine still needs, (C - Cb) per kelvin up to the
// group's own steady temperature, which lies the Temperature Offset below the target. With Cb = 1 / rate:
//   boost = target + (C * rate - 1) * (target - offset - T0), at most MAX_BOOST_C
// A cold start boosts up to the cap, a start a little below the target barely, and one whose group is already at its
// steady temperature not at all.
//
// Heat is counted in full-power seconds (heater duty 0..1 times seconds), so the heater's wattage is not needed. The
// boost ends once the heat delivered since the start reaches C * (target - T0), with T0 the boiler at the start and C
// this machine's need per kelvin, losses on the way included. C is learned:
//   - Back at the target, the heater's duty is averaged over BUCKET_MS. While the group still takes heat, the duty falls
//     off exponentially towards the steady loss; three buckets in a row give that steady duty and the heat still owed
//     (three-point exponential fit). The group is warm once less than WARM_EXCESS of duty is left above steady.
//   - The heat the PID added above steady since the boiler got back to the target, plus what is still owed, is what the
//     boost fell short by (negative when it gave too much). C's sample is the heat the boost delivered plus LEARN_GAIN
//     times that, per kelvin of (target - T0); a boost cut by its time limit so teaches too. Heat counted from
//     the switch instead would charge the boost with the losses of the hot boiler while it coasts, and the learning
//     would settle on the slowest warm-up.
// The last RING samples are kept; a sample outside the physical bounds counts as the bound it passed (a saved one
// outside them is dropped). C is their mean, without the highest and the lowest once the ring is full. Without a sample
// C defaults from the autotune's full-power rise (the boiler alone needs 1 / rate), below what the owner's machine
// learns.
//
// The controller's own stops are untouched: MAX_BOOST_C is below the steam temperature the boiler reaches daily, the boost
// ends after MAX_BOOST_MS whatever happens, and any shot, mode change or bad reading hands the boiler back to the target
// at once; a new brew temperature re-aims the boost at it, and a grind does not end it. The module refuses shots
// while holdsBrew() and flushes while holdsFlush(). Pure, no Arduino: test/fork/test_group_warmup.
namespace group_warmup {

constexpr float MAX_BOOST_C = 130.0f;       // highest boiler setpoint while boosting, raw boiler temperature
constexpr float MIN_BOOST_RISE_C = 1.0f;    // a boost less than this above the target is not worth it
constexpr float COLD_MARGIN_C = 5.0f;       // a start more than this below the target boosts
constexpr float LANDED_MARGIN_C = 0.5f;     // the coast ends this close above the target
constexpr float SETTLE_BAND_C = 2.0f;       // the boiler counts as at the target within this
constexpr uint32_t BUCKET_MS = 2 * 60000UL; // duty averaging period
constexpr float WARM_EXCESS = 0.003f;       // duty above steady left when warm: about 4 W, 2 to 3 C in the group
// The group's estimate for the UIs, after a boost: its temperature follows the boiler's, less the Temperature Offset,
// with this time constant (the owner's Classic, fitted: 1200 J/K over 5 W/K to the boiler and 0.4 W/K to the room,
// DERIVED). It counts as warm within GROUP_WARM_C of that steady value once the boiler is back at the target. A group
// 25 % slower than this is still about 3.5 C short when called warm; the duty fit, which teaches, keeps watching.
// The estimate outlives the boost and the fit: it goes on through shots, flushes and trips to Steam or Water, and
// follows a new brew temperature (#573), until standby or until the setting is turned off.
constexpr float GROUP_TAU_S = 220.0f;
constexpr float GROUP_WARM_C = 1.5f;
constexpr int32_t GROUP_LEFT_UNKNOWN = -1;  // groupSecondsLeft() without a basis
constexpr float GROUP_TEMP_UNKNOWN = -1.0f; // groupTempC() when nothing watches the group
constexpr float PREDICT_STEP_S = 2.0f;      // step and reach of the forward run behind groupSecondsLeft()
constexpr float PREDICT_MAX_S = 1800.0f;
constexpr float COAST_LOSS_DUTY = 0.03f; // the boiler's own loss in the coast, as duty: about what holds it at the target
constexpr int MIN_CUT_SHORT_BUCKETS = 2; // full buckets at the target before a start cut short can teach
constexpr float FLAT_DUTY = 0.002f;      // buckets closer than this: no decay left to fit
constexpr float MAX_DECAY_RATIO = 0.9f;  // slower decays are not extrapolated
// Longest boost, whatever C says: with the coast after it, shots wait at most about 10 minutes.
constexpr uint32_t MAX_BOOST_MS = 6 * 60000UL;
constexpr uint32_t MAX_SETTLE_MS = 40 * 60000UL;
constexpr uint32_t MAX_STEP_MS = 5000; // longer gaps between updates are not integrated
// Shots and flushes wait while the boiler is boosted or still above the target: its water is up to MAX_BOOST_C, and it
// would leave the group as boiling water and steam. A boiler not back at the target by this time after the boost (a stuck
// reading) frees them.
constexpr uint32_t MAX_COAST_HOLD_MS = 10 * 60000UL;
// A run with a target at or below this (the calibrations, tube fill and the web's cooling run 1 to 30 C) does not wait for
// the boost's heat, which would take many minutes to go: it starts, even mid-boost, and ends the boost. BrewGuard.h
// still refuses one through the group on a boiler above its limit. A flush has no such check, so with that target it
// waits until the boiler too is down here. Raw boiler temperature, C.
constexpr float COOL_RUN_C = 50.0f;
// A start that finds a process running waits this long for it to end: at power-on the Boiler Fill plugin runs the pump
// for a few seconds (5 s by default) just as Brew begins. Short, so that a shot pulled at once does not skew T0; a start
// still busy after it hands over to plain heating. A process begun after the start ends the boost as usual.
constexpr uint32_t START_WAIT_MS = 15UL * 1000UL;
constexpr float DEFAULT_RATE_C_PER_S = 1.2f; // boiler rise at full power without an autotune
// C default = factor / rate, for a machine without a profile entry: safe on the heaviest single boiler in the ADR 50
// table (a Silvia, whose boiler outweighs its group); the model fitted to the owner's Classic learns about 2.7.
constexpr float DEFAULT_C_FACTOR = 1.6f;
constexpr float MIN_C_FACTOR = 1.0f; // C bounds, times 1 / rate: never less than the boiler alone,
constexpr float MAX_C_FACTOR = 6.0f; // never more than the boiler and five times it again
constexpr int RING = 5;
constexpr float DECODE_SLACK = 0.0006f; // half the saved resolution, with room for float error
// The first guess for a machine profile, as a factor on 1 / rate like DEFAULT_C_FACTOR, so that it follows the
// machine's own heater; 0 for a profile without one. The table, with its sources and estimates, is in ADR 50: 90 % of
// (boiler + group with portafilter) / boiler, the group's share scaled from the owner's Classic (2026-12-24, #380).
// Dual boilers and the Dedica's thermoblock keep DEFAULT_C_FACTOR.
struct ProfileGuess {
    float factor; // first guess, times 1 / rate; 0 for none
    float rate;   // C/s at full power to use when no autotune has measured it; 0 for none
};

inline ProfileGuess profileGuess(const char *profileId) {
    struct Entry {
        const char *id;
        ProfileGuess guess;
    };
    // The rates are the fastest of each profile's boilers, so that without an autotune the boost errs small.
    static constexpr Entry kTable[] = {
        {"gaggia-classic", {2.4f, 1.5f}},     // aluminium boiler, as the owner's (1.48 C/s measured)
        {"gaggia-classic-pro", {2.3f, 1.5f}}, // aluminium or brass boiler: the brass one's factor
        {"rancilio-silvia", {1.6f, 0.65f}},   // 0.3 l boiler, heavier than the group
        {"delonghi-ecp", {1.6f, 1.2f}},       // 180 ml boiler, light 51 mm group
    };
    if (profileId != nullptr)
        for (const Entry &e : kTable)
            if (std::strcmp(profileId, e.id) == 0)
                return e.guess;
    return {0.0f, 0.0f};
}
// Of the heat added to a boost, about two thirds reach the group before the boiler is back at the target. Fitted to a
// two-mass model of the owner's first cold start (2026-12-24, #380); 3 overcorrected there and held 130 C for minutes.
constexpr float LEARN_GAIN = 1.5f;

// The last RING samples, oldest first.
struct Ring {
    float v[RING] = {};
    int n = 0;

    void add(float x) {
        if (n == RING) {
            for (int i = 1; i < RING; i++)
                v[i - 1] = v[i];
            n--;
        }
        v[n++] = x;
    }

    // Mean; once full, without the highest and the lowest.
    float estimate(float fallback) const {
        if (n == 0)
            return fallback;
        float sum = 0.0f, lo = v[0], hi = v[0];
        for (int i = 0; i < n; i++) {
            sum += v[i];
            lo = std::fmin(lo, v[i]);
            hi = std::fmax(hi, v[i]);
        }
        if (n == RING)
            return (sum - lo - hi) / static_cast<float>(n - 2);
        return sum / static_cast<float>(n);
    }

    // "c1,c2,..", for the settings.
    std::string encode() const {
        std::string out;
        char buf[16];
        for (int i = 0; i < n; i++) {
            std::snprintf(buf, sizeof buf, i ? ",%.3f" : "%.3f", v[i]);
            out += buf;
        }
        return out;
    }

    // Anything unreadable or outside [lo, hi] is skipped: a damaged setting costs samples, never a wrong boost.
    static Ring decode(const std::string &s, float lo, float hi) {
        Ring r;
        const char *p = s.c_str();
        while (*p) {
            char *end = nullptr;
            const float x = std::strtof(p, &end);
            if (end == p)
                break;
            // Saved with 3 decimals: a sample clamped to a bound may round just past it.
            if (std::isfinite(x) && x >= lo - DECODE_SLACK && x <= hi + DECODE_SLACK)
                r.add(std::fmin(hi, std::fmax(lo, x)));
            p = end;
            if (*p == ',')
                p++;
        }
        return r;
    }
};

enum class Phase : uint8_t {
    Idle,   // no start seen yet, or the feature is off
    Boost,  // boiler held at boostSetpoint()
    Coast,  // handed back to the target, boiler still above it
    Settle, // at the target, waiting for the group
    Done,   // warm, or the warm-up was cut short; the group's estimate goes on
};

class Warmup {
  public:
    // rate: the boiler's rise at full power in C/s from the autotune, 0 when unknown. learned: the saved samples.
    // groupOffset: how far below the boiler the group settles at brew temperature (see setGroupOffset). cFactor: the
    // machine profile's first guess (profileGuess()), 0 for none; a learned value always wins over it.
    // profileRate: the profile's rate (profileGuess()) for when no autotune measured one.
    void configure(const std::string &learned, float rate, float groupOffset = 0.0f, float cFactor = 0.0f,
                   float profileRate = 0.0f) {
        this->rate = rate > 0.0f ? rate : profileRate > 0.0f ? profileRate : DEFAULT_RATE_C_PER_S;
        setGroupOffset(groupOffset);
        samples = Ring::decode(learned, minC(), maxC());
        fallbackC = std::fmin(maxC(), std::fmax(minC(), (cFactor > 0.0f ? cFactor : DEFAULT_C_FACTOR) / this->rate));
    }

    // The boiler setpoint minus the shown target at the current target. That is the Temperature Offset, or less where
    // the offset scales down below 95 C. Keeps the learned samples.
    void setGroupOffset(float groupOffset) { this->groupOffset = groupOffset > 0.0f ? groupOffset : 0.0f; }

    // Call every control cycle. boiler: raw boiler reading, C; duty: heater output 0..1; target: the raw boiler setpoint
    // the machine would use, 0 when it heats nothing (standby); idle: in Brew or Grind with no shot, flush or other
    // process (a grind does not count); enabled: the user's setting. Returns the setpoint to send.
    float update(uint32_t nowMs, float boiler, float duty, float target, bool idle, bool enabled) {
        const float setpoint = step(nowMs, boiler, duty, target, idle, enabled);
        // The hold outlives the boost: a boost cut short (a trip to Steam or Water, the setting off, a bad reading)
        // leaves the boiler as hot as a finished one, so it lasts until the boiler is back at the target, judged in Brew
        // only: a trip to Steam must not free shots while the boiler is above brew temperature, nor Water's lower target keep
        // them held.
        lastBoiler = boiler;
        if (phase == Phase::Boost) {
            hold = true;
            holdSinceMs = nowMs;
        } else if (hold && idle && target > 0.0f && boiler > 0.0f &&
                   (boiler <= target + LANDED_MARGIN_C || coolRun(boiler, target))) {
            hold = false;
        }
        if (watched && phase != Phase::Idle)
            watchGroup(boiler, target, idle);
        return setpoint;
    }

  private:
    // One step of the group's estimate. Only an idle Brew has the brew temperature as its target: a shot's phases, Steam
    // and Water have their own, and leave the group's as it was.
    void watchGroup(float boiler, float target, bool idle) {
        if (idle) {
            if (phase == Phase::Done && std::fabs(target - startTarget) > 0.01f) {
                startTarget = target;
                forgetWarm();
            }
            startOffset = groupOffset;
        }
        if (!(boiler > 0.0f))
            return; // a bad reading: the estimate waits for the next good one
        groupEst += lastDt / GROUP_TAU_S * (boiler - groupOffset - groupEst);
        if (!hold && groupEst >= startTarget - startOffset - GROUP_WARM_C)
            groupWarmEst = true;
        if (!groupWarmEst)
            updateGroupLeft(boiler);
    }

    // The group was warm for another brew temperature: judged and counted down afresh.
    void forgetWarm() {
        groupLeftS = -1.0f;
        groupWarmEst = false;
    }

    static bool coolTarget(float target) { return target > 0.0f && target <= COOL_RUN_C; }

    static bool coolRun(float boiler, float target) { return coolTarget(target) && boiler > 0.0f && boiler <= COOL_RUN_C; }

    float step(uint32_t nowMs, float boiler, float duty, float target, bool idle, bool enabled) {
        const bool started = target > 0.0f && lastTarget <= 0.0f;
        lastTarget = target;
        const uint32_t stepMs = haveLast ? nowMs - lastMs : 0;
        lastMs = nowMs;
        haveLast = true;
        const float dt = stepMs <= MAX_STEP_MS ? static_cast<float>(stepMs) / 1000.0f : 0.0f;
        lastDt = dt;

        if (!enabled || target <= 0.0f) {
            if (target <= 0.0f || phase != Phase::Idle)
                phase = target <= 0.0f ? Phase::Idle : Phase::Done;
            if (!enabled)
                watched = warm = false; // nothing watches the group any more
            pendingStart = false;
            return target;
        }
        if (started) {
            pendingStart = true;
            pendingSinceMs = nowMs;
            pendingTarget = target;
        } else if (pendingStart && std::fabs(target - pendingTarget) > 0.01f) {
            pendingStart = false; // another mode or target while waiting (Water, then Brew): not a start in Brew
            phase = Phase::Done;
            warm = false; // nor is an earlier start's warm group still warm
            boosted = watched = false;
        }
        if (pendingStart && boiler > 0.0f && (idle || nowMs - pendingSinceMs >= START_WAIT_MS))
            begin(nowMs, boiler, target, idle);

        if (phase == Phase::Boost || phase == Phase::Coast || phase == Phase::Settle) {
            if (!idle || !(boiler > 0.0f)) {
                if (phase == Phase::Settle && boiler > 0.0f)
                    learnFromCutShort();
                phase = Phase::Done; // a shot, a mode change or a bad reading: plain heating from here
                return target;
            }
            if (std::fabs(target - startTarget) > 0.01f)
                retarget(nowMs, target);
        }
        switch (phase) {
        case Phase::Boost:
            delivered += duty * dt;
            if (delivered < usedC * (startTarget - t0) && nowMs - phaseStartMs < MAX_BOOST_MS)
                return boostC;
            learnable = !retargeted;
            phase = Phase::Coast;
            return target;
        case Phase::Coast:
            if (boiler <= target + LANDED_MARGIN_C)
                startSettle(nowMs);
            return target;
        case Phase::Settle:
            landedHeat += duty * dt;
            landedTime += dt;
            settle(nowMs, boiler, duty, dt, target);
            return target;
        default:
            return target;
        }
    }

  public:
    Phase getPhase() const { return phase; }
    bool isBoosting() const { return phase == Phase::Boost; }
    // A shot must wait: the boiler is boosted, or not yet back down at the target. A run with a cool target does not.
    bool holdsBrew(uint32_t nowMs) const { return !coolTarget(lastTarget) && holdsFlush(nowMs); }
    // A flush must wait, for the same heat.
    bool holdsFlush(uint32_t nowMs) const {
        if (!hold || coolRun(lastBoiler, lastTarget))
            return false;
        return phase == Phase::Boost || nowMs - holdSinceMs < MAX_COAST_HOLD_MS;
    }
    // The group is warm: the heater no longer feeds it, seen at the target.
    bool isWarm() const { return phase == Phase::Done && warm; }
    float heatNeed() const { return samples.estimate(fallbackC); }
    // True once after a start that gave a sample; then save learned().
    bool takeLearned() {
        const bool l = learnedNew;
        learnedNew = false;
        return l;
    }
    std::string learned() const { return samples.encode(); }
    float lastSample() const { return lastC; }
    float lastSteadyDuty() const { return steadyDuty; }

    // What the warm-up knows about the group. After a boost, warming until the estimate (GROUP_TAU_S) says warm, which
    // comes minutes before the duty fit can; a start while hot has no boost to go on and its group may well be warm, so
    // it is unknown until the fit says warm, and for good when a shot or a mode change comes first. Unknown too with the
    // feature off and before the first start.
    enum class Group : uint8_t { Unknown, Warming, Warm };
    Group groupState() const {
        if (!watched || phase == Phase::Idle)
            return Group::Unknown;
        return groupWarmEst ? Group::Warm : Group::Warming;
    }

    // Seconds until the group counts as warm, from the estimate; GROUP_LEFT_UNKNOWN while boosting (the heat still to
    // come is not known yet) or when nothing watches the group. It only counts down, except after a new brew temperature,
    // and is 0 only once the group counts as warm: a count that ran out early stays at 1.
    int32_t groupSecondsLeft() const {
        const Group group = groupState();
        if (group == Group::Warm)
            return 0;
        if (group == Group::Unknown || phase == Phase::Boost || groupLeftS < 0.0f)
            return GROUP_LEFT_UNKNOWN;
        return std::max<int32_t>(1, static_cast<int32_t>(std::ceil(groupLeftS)));
    }

    // The estimated group temperature, on the shown scale (the boiler less the Temperature Offset); GROUP_TEMP_UNKNOWN
    // when nothing watches the group.
    float groupTempC() const { return groupState() == Group::Unknown ? GROUP_TEMP_UNKNOWN : groupEst; }

    // Seconds until the boost ends, 0 outside it: the heat still owed at full power, or the time limit if sooner. The
    // heater runs near full power during a boost, so this is close; it can run a little longer, never past the limit.
    // It says nothing about the coast back down to the target, which still holds shots.
    uint32_t boostSecondsLeft(uint32_t nowMs) const {
        if (phase != Phase::Boost)
            return 0;
        const float heatLeft = std::fmax(0.0f, usedC * (startTarget - t0) - delivered);
        const uint32_t elapsed = nowMs - phaseStartMs;
        const float capLeft = elapsed < MAX_BOOST_MS ? static_cast<float>(MAX_BOOST_MS - elapsed) / 1000.0f : 0.0f;
        return static_cast<uint32_t>(std::ceil(std::fmin(heatLeft, capLeft)));
    }

    // The setpoint of the boost under way, raw C.
    float boostSetpoint() const { return boostC; }

  private:
    float boostFor(float boiler, float target) const {
        const float rise = (usedC * rate - 1.0f) * (target - groupOffset - boiler);
        return std::fmin(MAX_BOOST_C, target + std::fmax(0.0f, rise));
    }

    float minC() const { return MIN_C_FACTOR / rate; }
    float maxC() const { return MAX_C_FACTOR / rate; }

    void begin(uint32_t nowMs, float boiler, float target, bool idle) {
        pendingStart = false;
        t0 = boiler;
        startTarget = target;
        usedC = heatNeed();
        delivered = 0.0f;
        landedHeat = 0.0f;
        landedTime = 0.0f;
        learnable = false;
        warm = false;
        boosted = watched = false;
        retargeted = false;
        groupEst = boiler; // after a cool-down the group is about as warm as the boiler, a little warmer if anything
        startOffset = groupOffset;
        forgetWarm();
        phaseStartMs = nowMs;
        if (!idle)
            phase = Phase::Done;
        else if (boiler < target - COLD_MARGIN_C && (boostC = boostFor(boiler, target)) >= target + MIN_BOOST_RISE_C) {
            phase = Phase::Boost;
            boosted = watched = true;
        } else
            startSettle(nowMs); // already hot: only watch for the group
    }

    // A new brew temperature while warming up, such as another profile picked: the group is as cold as it was, so the
    // warm-up goes on towards the new target, and shots stay held until the boiler is down at it. Ending the boost here
    // would free shots at once below the new target, on a cold group. The heat delivered so far still counts; the
    // morning no longer teaches, since its heat went partly to another target.
    void retarget(uint32_t nowMs, float target) {
        startTarget = target;
        learnable = false;
        retargeted = true;
        forgetWarm();
        if (phase == Phase::Boost)
            boostC = std::fmax(target, boostFor(t0, target));
        else if (phase == Phase::Settle) {
            if (boosted) { // a lower target leaves the boosted boiler above it; update() frees shots once it is down there
                hold = true;
                holdSinceMs = nowMs;
            }
            startSettle(nowMs);
        }
    }

    // Runs the estimate forward: the boiler coasts down with the heater off, giving its heat to the group (whose share
    // of the heat need is C * rate - 1 times the boiler's) and some to the room, until it is back at the target; then the group
    // closes in on steady. Not known while boosting, since the heat still to come is not known yet. The count never goes up.
    void updateGroupLeft(float boiler) {
        if (phase == Phase::Boost) {
            groupLeftS = -1.0f;
            return;
        }
        const float steady = startTarget - startOffset;
        const float groupShare = std::fmax(0.1f, usedC * rate - 1.0f);
        float b = boiler, g = groupEst, t = 0.0f;
        bool landed = !hold;
        while (t < PREDICT_MAX_S && !(landed && g >= steady - GROUP_WARM_C)) {
            const float flow = (b - startOffset - g) / GROUP_TAU_S;
            g += flow * PREDICT_STEP_S;
            if (!landed) {
                b = std::fmax(startTarget, b - (groupShare * flow + COAST_LOSS_DUTY * rate) * PREDICT_STEP_S);
                landed = b <= startTarget + LANDED_MARGIN_C;
            } else {
                b = startTarget;
            }
            t += PREDICT_STEP_S;
        }
        groupLeftS = groupLeftS < 0.0f ? t : std::fmin(t, std::fmax(0.0f, groupLeftS - lastDt));
    }

    void startSettle(uint32_t nowMs) {
        phase = Phase::Settle;
        phaseStartMs = nowMs;
        sawBand = false;
        resetBuckets(nowMs);
    }

    // The duty fit, or the time limit, says warm. That is a measurement: the estimate goes on from there, also after a start
    // without a boost.
    void finishWarm() {
        phase = Phase::Done;
        warm = true;
        groupEst = watched ? std::fmax(groupEst, startTarget - groupOffset - GROUP_WARM_C) : startTarget - groupOffset;
        watched = true;
        groupWarmEst = true;
    }

    void resetBuckets(uint32_t nowMs) {
        bucketStartMs = nowMs;
        bucketSum = 0.0f;
        bucketTime = 0.0f;
        buckets = 0;
    }

    void settle(uint32_t nowMs, float boiler, float duty, float dt, float target) {
        if (nowMs - phaseStartMs >= MAX_SETTLE_MS) {
            finishWarm(); // whatever the duty does, the group has had its time
            return;
        }
        if (std::fabs(boiler - target) > SETTLE_BAND_C) {
            // Still on the way to the target, or a draw of hot water: start the buckets again, and if the boiler had
            // been at the target, this start teaches nothing.
            if (sawBand)
                learnable = false;
            resetBuckets(nowMs);
            return;
        }
        sawBand = true;
        bucketSum += duty * dt;
        bucketTime += dt;
        if (nowMs - bucketStartMs < BUCKET_MS)
            return;
        m[0] = m[1];
        m[1] = m[2];
        m[2] = bucketTime > 0.0f ? bucketSum / bucketTime : 0.0f;
        buckets++;
        bucketStartMs = nowMs;
        bucketSum = 0.0f;
        bucketTime = 0.0f;
        if (buckets < 3)
            return;

        // m[2] is the mean of the last bucket. An excess e above steady decaying by r per bucket gives m[1] - m[2] = d2,
        // m[0] - m[1] = d1 = d2 / r, and leaves e = d2 * r / (1 - r) in m[2]; it decays on with tau = bucket / -ln(r).
        const float d1 = m[0] - m[1];
        const float d2 = m[1] - m[2];
        float excess = 0.0f, owed = 0.0f;
        if (d2 > FLAT_DUTY * 0.5f && d1 > d2) {
            const float r = std::fmin(d2 / d1, MAX_DECAY_RATIO);
            excess = d2 * r / (1.0f - r);
            const float tau = (static_cast<float>(BUCKET_MS) / 1000.0f) / -std::log(r);
            owed = excess * tau;
        } else if (std::fabs(d2) >= FLAT_DUTY) {
            return; // rising, or not yet a clean decay: wait for the next bucket
        }
        if (excess > WARM_EXCESS)
            return;
        steadyDuty = m[2] - excess;
        finishWarm();
        if (!learnable || startTarget - t0 <= 1.0f)
            return;
        // Heat above steady since the boiler got back to the target, and what is still owed: the group's remaining need
        // (negative when the boost gave too much and the group feeds the boiler).
        const float shortfall = landedHeat - steadyDuty * landedTime + owed;
        const float sample = (delivered + LEARN_GAIN * shortfall) / (startTarget - t0);
        // Clamped, not dropped: a start far short of its need says the need is larger, and dropping it would keep the
        // machine on its first guess for good.
        lastC = std::fmin(maxC(), std::fmax(minC(), sample));
        samples.add(lastC);
        learnedNew = true;
    }

    // A start cut short by a shot before the group was warm still says the need was at least this much: the excess
    // decays, so the last full bucket's mean lies above the steady duty, and the heat above it since the boiler got
    // back to the target is less than the group took. That only ever raises the learned need, and never past what the
    // full sample would have given; a need that was too high waits for a quiet morning to come down.
    void learnFromCutShort() {
        // Only while the duty still falls: rising, the boost gave too much, and the last bucket is no bound on steady.
        if (!learnable || buckets < MIN_CUT_SHORT_BUCKETS || m[1] - m[2] <= FLAT_DUTY * 0.5f || startTarget - t0 <= 1.0f)
            return;
        const float atLeast = std::fmax(0.0f, landedHeat - m[2] * landedTime);
        const float bound = std::fmin(maxC(), (delivered + LEARN_GAIN * atLeast) / (startTarget - t0));
        // Adding to a full ring also drops its oldest sample, so keep the bound only if the estimate rises with it.
        Ring raised = samples;
        raised.add(bound);
        if (bound <= usedC || raised.estimate(fallbackC) <= samples.estimate(fallbackC))
            return;
        lastC = bound;
        samples = raised;
        learnedNew = true;
    }

    Ring samples;
    float rate = DEFAULT_RATE_C_PER_S;
    float fallbackC = DEFAULT_C_FACTOR / DEFAULT_RATE_C_PER_S;
    float groupOffset = 0.0f;
    Phase phase = Phase::Idle;
    bool haveLast = false;
    uint32_t lastMs = 0;
    float lastTarget = 0.0f;
    bool pendingStart = false;
    uint32_t pendingSinceMs = 0;
    bool hold = false;
    uint32_t holdSinceMs = 0; // when the boost last ran
    float lastBoiler = 0.0f;  // the reading at the last update()
    float pendingTarget = 0.0f;
    float t0 = 0.0f, startTarget = 0.0f, usedC = 0.0f, boostC = 0.0f;
    float delivered = 0.0f, landedHeat = 0.0f, landedTime = 0.0f;
    bool learnable = false, warm = false, sawBand = false;
    bool boosted = false;     // this start began with a boost
    bool retargeted = false;  // the brew temperature changed during this start
    bool watched = false;     // groupEst has a basis: a boost since the start, or a group the duty fit called warm
    float startOffset = 0.0f; // the offset at startTarget: Steam and Water have their own
    float groupEst = 0.0f;    // estimated group temperature, shown C
    bool groupWarmEst = false;
    float groupLeftS = -1.0f; // seconds until warm last reported, below 0 before the first
    float lastDt = 0.0f;
    uint32_t phaseStartMs = 0, bucketStartMs = 0;
    float bucketSum = 0.0f, bucketTime = 0.0f;
    float m[3] = {};
    int buckets = 0;
    bool learnedNew = false;
    float lastC = 0.0f, steadyDuty = 0.0f;
};

} // namespace group_warmup

#endif
