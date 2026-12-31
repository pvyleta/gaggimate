#ifndef BREW_GUARD_H
#define BREW_GUARD_H

#include <cmath>
#include <cstdint>

// The boiler's temperature at the start of a shot (#470). After steam a boiler takes many minutes to fall back to brew
// temperature, and a shot started meanwhile sends steam and near-boiling water through the group head. So: above
// brewLimit() no shot starts; at or below it, but more than OFF_TARGET_C from the target, a start asks first.
//
// A person can cool the boiler: cold tank water goes through it and out of the steam wand, with the heater off. The wand,
// because the first water out of a boiler above 100 C is steam, and hands or a portafilter may be at the group. Cooling
// ends it when the reading is about to reach the target, when the boiler stops cooling (the steam valve shut, or the tank empty)
// or after COOLING_MAX_S. The reading trails the boiler, so full flow up to the target leaves the boiler far below it: over the
// last TAPER_C the flow falls in step with the distance, and the pump stops as soon as the fall that is still to come ends at the
// target.
//
// The web UI's Calibration page cools further, to COLD_C (#689): full flow to the end, no forecast, and then Standby
// (Controller::startCooling()), since Brew would heat the boiler again.
//
// All temperatures are the shown ones, with the Temperature Offset taken off. This is not one of the controller's safety
// stops and changes none of them. Pure, no Arduino: test/fork/test_brew_guard.
namespace brew_guard {

constexpr float BREW_MAX_C = 98.0f;          // no shot above this,
constexpr float ABOVE_TARGET_C = 2.0f;       // or above the target by more than this where that is hotter (the owner, 2026-12-24)
constexpr float OFF_TARGET_C = 2.0f;         // a shot further than this from the target asks first
constexpr float COOLING_ABOVE_C = 5.0f;      // cooling is offered further than this above the target, and above brewLimit()
constexpr uint32_t ASK_OPEN_MS = 60000UL;    // a second press of the brew switch answers the question this long
constexpr float COOLING_PRESSURE_BAR = 1.0f; // the owner wants a gentle stream; 2 bar gave 8 ml/s (BENCH 2026-12-25, #488)
constexpr uint32_t COOLING_MAX_S = 180;      // from 154 C only steam leaves for the first 70 s: 90 s ended it at 112 C (BENCH
                                             // 2026-12-28, #499). About a litre at that pressure, were it all water
constexpr uint32_t STALL_MS = 40000UL;       // cooling ends unless the reading falls STALL_C within this time. At the start
constexpr float STALL_C = 3.0f;              // a person opens the steam valve, steam leaves before any water, and the
                                             // reading trails: 20 s was too short (BENCH 2026-12-26, #524). Below about
                                             // 105 C a boiler without water falls more slowly than this (BENCH 2026-12-24, #495)
constexpr float TAPER_C = 12.0f;             // cooling gives less water from this far above the target,
constexpr float TAPER_FULL_ML_S = 6.0f;      // from about what 1 bar gives through the open wand (DERIVED from 2 bar)
constexpr float TAPER_MIN_ML_S = 2.0f;       // down to this: at 3 the reading went on to 4 C under the target (#499)
constexpr float TAPER_STEP_ML_S = 0.5f;      // a change of flow is a message to the controller
constexpr float FORECAST_S = 8.0f;           // without water the reading falls on by its slope times this: 6 to 9 s in the
                                             // three logged coolings (BENCH 2026-12-25 and 26, #499)
constexpr float FORECAST_MAX_C = 5.0f;       // but no more than this, or than brewLimit() leaves: it never
                                             // ends where cooling is still offered
constexpr float COLD_C = 48.0f;              // a PID autotune needs a boiler below 50 C. Without water the reading fell on by
                                             // about 4 C (BENCH 2026-12-31, #689), and in the last 40 s with it by about 9 C
constexpr uint32_t COOLED_FOR_MS = 500;      // there for this long, so that one low reading does not end it
constexpr uint32_t RESULT_SHOWN_MS = 120000UL; // how long the UIs show how the cooling ended

inline float brewLimit(float target) { return std::fmax(BREW_MAX_C, target + ABOVE_TARGET_C); }

inline bool tooHot(float shown, float target) { return shown > brewLimit(target); }

// A missing reading (0 or below) counts as off the target: a start then asks.
inline bool offTarget(float shown, float target) { return !(shown > 0.0f) || std::fabs(shown - target) > OFF_TARGET_C; }

inline bool coolingUseful(float shown, float target) { return tooHot(shown, target) || shown > target + COOLING_ABOVE_C; }

enum class Hold : uint8_t { None, WarmUp, TooHot };

enum class Result : uint8_t { None, Cooled, Stalled, TimedOut, TankLow, Stopped };

// How long until the boiler has fallen to a temperature, from its last SAMPLES readings. Under a flush of cold water it
// falls about straight: secondsTo(). Left alone it falls in two parts, secondsToAlone(): fast while it shares its heat with
// the group, then slowly to the room. How much of its heat goes which way depends on how long it was hot, so the readings
// decide that; the two time constants are the machine's.
class FallEstimate {
  public:
    static constexpr int SAMPLES = 13;
    static constexpr int MIN_SAMPLES = 7;
    static constexpr float ROOM_C = 25.0f;
    // Fitted to three falls logged on the owner's Classic, whose boiler has extra insulation (BENCH, 2026-12-24 and 25,
    // #495). A boiler that loses heat faster falls sooner than this says, until the last minutes.
    static constexpr float GROUP_TAU_S = 70.0f;
    static constexpr float ROOM_TAU_S = 2500.0f;
    static constexpr int32_t MAX_ALONE_S = 7200;
    static constexpr float HEATING_PERCENT = 20.0f; // above this the heater shapes the readings; at a held target it is under 5
    static constexpr int32_t UNKNOWN = -1;

    explicit FallEstimate(uint32_t sampleMs) : sampleMs(sampleMs) {}

    void reset() { count = 0; }

    void add(uint32_t nowMs, float temp) {
        if (!(temp > 0.0f) || (count > 0 && nowMs - lastMs < sampleMs))
            return;
        // A gap or a rise: the fall before it says nothing about the one from here.
        if (count > 0 && (nowMs - lastMs > 4 * sampleMs || temp > samples[count - 1].temp + RISE_C))
            count = 0;
        if (count == SAMPLES) {
            for (int i = 1; i < SAMPLES; i++)
                samples[i - 1] = samples[i];
            count--;
        }
        samples[count++] = {nowMs, temp};
        lastMs = nowMs;
    }

    int32_t secondsTo(float goal) const {
        if (count < MIN_SAMPLES || goal <= ROOM_C)
            return UNKNOWN;
        const Sample &first = samples[0], &last = samples[count - 1];
        if (last.temp <= goal)
            return 0;
        if (first.temp - last.temp < MIN_FALL_C)
            return UNKNOWN;
        const float seconds = static_cast<float>(last.ms - first.ms) / 1000.0f;
        const float tau = seconds / std::log((first.temp - ROOM_C) / (last.temp - ROOM_C));
        return static_cast<int32_t>(std::ceil(tau * std::log((last.temp - ROOM_C) / (goal - ROOM_C))));
    }

    // How fast the reading fell over the last RATE_MS, C/s; 0 while unknown or when it rose.
    float rate() const {
        if (count == 0)
            return 0.0f;
        const Sample &last = samples[count - 1];
        for (int i = count - 1; i >= 0; i--) {
            const uint32_t ago = last.ms - samples[i].ms;
            if (ago >= RATE_MS)
                return std::fmax(0.0f, (samples[i].temp - last.temp) * 1000.0f / static_cast<float>(ago));
        }
        return 0.0f;
    }

    int32_t secondsToAlone(float goal) const {
        if (count < MIN_SAMPLES || goal <= ROOM_C)
            return UNKNOWN;
        const Sample &last = samples[count - 1];
        if (last.temp <= goal)
            return 0;
        if (samples[0].temp - last.temp < MIN_FALL_C)
            return UNKNOWN;
        // Least squares for toGroup * exp(-t / GROUP_TAU_S) + toRoom * exp(-t / ROOM_TAU_S), with t = 0 now.
        float gg = 0.0f, gr = 0.0f, rr = 0.0f, gy = 0.0f, ry = 0.0f;
        for (int i = 0; i < count; i++) {
            const float ago = static_cast<float>(last.ms - samples[i].ms) / 1000.0f;
            const float g = std::exp(ago / GROUP_TAU_S), r = std::exp(ago / ROOM_TAU_S), y = samples[i].temp - ROOM_C;
            gg += g * g;
            gr += g * r;
            rr += r * r;
            gy += g * y;
            ry += r * y;
        }
        const float det = gg * rr - gr * gr;
        float toGroup = (gy * rr - ry * gr) / det;
        float toRoom = (ry * gg - gy * gr) / det;
        if (!(toGroup > 0.0f)) { // slower than the room alone: the fall has only begun
            toGroup = 0.0f;
            toRoom = last.temp - ROOM_C;
        }
        int32_t low = 0, high = MAX_ALONE_S;
        while (high - low > 1) {
            const int32_t mid = low + (high - low) / 2;
            const float t = static_cast<float>(mid);
            if (ROOM_C + toGroup * std::exp(-t / GROUP_TAU_S) + toRoom * std::exp(-t / ROOM_TAU_S) > goal)
                low = mid;
            else
                high = mid;
        }
        return high < MAX_ALONE_S ? high : UNKNOWN;
    }

  private:
    static constexpr float RISE_C = 1.0f;
    static constexpr float MIN_FALL_C = 0.5f;
    static constexpr uint32_t RATE_MS = 3000;
    struct Sample {
        uint32_t ms;
        float temp;
    };
    uint32_t sampleMs;
    Sample samples[SAMPLES] = {};
    int count = 0;
    uint32_t lastMs = 0;
};

// One run of cold water through the boiler.
class Cooling {
  public:
    // `toCold`: down to COLD_C, whatever the target.
    void start(uint32_t nowMs, float shown, float target, bool toCold = false) {
        running = true;
        result = Result::None;
        startMs = markMs = nowMs;
        mark = shown;
        cold = toCold;
        goal = toCold ? COLD_C : target;
        belowSince = 0;
        below = false;
        fell = false;
        fall.reset();
    }

    // Call every control cycle while it runs. Returns why the run has to end, or None.
    Result update(uint32_t nowMs, float shown, bool tankLow) {
        if (!running)
            return Result::None;
        fall.add(nowMs, shown);
        if (shown > 0.0f && shown - fallToCome() <= goal) {
            if (!below) {
                below = true;
                belowSince = nowMs;
            } else if (nowMs - belowSince >= COOLED_FOR_MS) {
                return finish(nowMs, Result::Cooled);
            }
        } else {
            below = false;
        }
        if (tankLow)
            return finish(nowMs, Result::TankLow);
        if (shown > 0.0f && shown <= mark - STALL_C) {
            mark = shown;
            markMs = nowMs;
            fell = true;
        }
        // The last degrees go slowly when the metal still gives off its heat from steaming: cool enough for a shot is cooled.
        // A reading that never fell means no water, however low it is.
        if (nowMs - markMs >= STALL_MS)
            return finish(nowMs, fell && !cold && shown > 0.0f && !tooHot(shown, goal) ? Result::Cooled : Result::Stalled);
        if (nowMs - startMs >= COOLING_MAX_S * 1000UL)
            return finish(nowMs, Result::TimedOut);
        return Result::None;
    }

    // How much further the reading falls when the water stops now, C.
    float fallToCome() const {
        return cold ? 0.0f : std::fmin(std::fmin(FORECAST_MAX_C, brewLimit(goal) - goal), FORECAST_S * fall.rate());
    }

    // The most water to give now, ml/s; 0 for no limit but the pressure. A missing reading gets the least.
    float flowLimit(float shown) const {
        const float above = shown - goal;
        if (cold || above >= TAPER_C)
            return 0.0f;
        const float flow = std::ceil(TAPER_FULL_ML_S * above / TAPER_C / TAPER_STEP_ML_S) * TAPER_STEP_ML_S;
        return std::fmax(TAPER_MIN_ML_S, flow);
    }

    // Something else ended the run: a person, the brew switch, a mode change.
    void stopped(uint32_t nowMs) {
        if (running)
            finish(nowMs, Result::Stopped);
    }

    // A new process or mode: how the last run ended no longer matters.
    void forget() {
        if (!running)
            result = Result::None;
    }

    bool isRunning() const { return running; }
    float goalTemp() const { return goal; } // of the running or the last one, C; 0 before the first
    Result lastResult(uint32_t nowMs) const { return nowMs - endMs < RESULT_SHOWN_MS ? result : Result::None; }

    // Seconds until the water stops, at most what is left of COOLING_MAX_S; -1 while unknown or not running.
    int32_t secondsLeft(uint32_t nowMs) const {
        const int32_t left = running ? fall.secondsTo(goal + fallToCome()) : FallEstimate::UNKNOWN;
        if (left < 0)
            return FallEstimate::UNKNOWN;
        const uint32_t elapsed = (nowMs - startMs) / 1000UL;
        const int32_t cap = elapsed < COOLING_MAX_S ? static_cast<int32_t>(COOLING_MAX_S - elapsed) : 0;
        return left < cap ? left : cap;
    }

  private:
    Result finish(uint32_t nowMs, Result r) {
        running = false;
        result = r;
        endMs = nowMs;
        return r;
    }

    bool running = false;
    Result result = Result::None;
    uint32_t startMs = 0, markMs = 0, belowSince = 0, endMs = 0;
    float mark = 0.0f, goal = 0.0f;
    bool cold = false;
    bool below = false;
    bool fell = false; // by STALL_C at least once
    FallEstimate fall{500};
};

} // namespace brew_guard

#endif // BREW_GUARD_H
