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
// ends it at the target, when the boiler stops cooling (the steam valve shut, or the tank empty) or after COOLING_MAX_S.
//
// All temperatures are the shown ones, with the Temperature Offset taken off. This is not one of the controller's safety
// stops and changes none of them. Pure, no Arduino: test/fork/test_brew_guard.
namespace brew_guard {

constexpr float BREW_MAX_C = 98.0f;       // no shot above this,
constexpr float ABOVE_TARGET_C = 2.0f;    // or above the target by more than this where that is hotter (the owner, 2026-12-24)
constexpr float OFF_TARGET_C = 2.0f;      // a shot further than this from the target asks first
constexpr float COOLING_ABOVE_C = 5.0f;   // cooling is offered further than this above the target, and above brewLimit()
constexpr uint32_t ASK_OPEN_MS = 60000UL; // a second press of the brew switch answers the question this long
constexpr uint32_t COOLING_MAX_S = 60;    // about half a litre at the steam wand's flow
constexpr uint32_t STALL_MS = 20000UL;    // cooling ends unless the reading falls STALL_C within this time,
constexpr float STALL_C = 2.0f;           // which also leaves time to open the steam valve after the start
constexpr uint32_t COOLED_FOR_MS = 500;   // at the target for this long, so that one low reading does not end it
constexpr uint32_t RESULT_SHOWN_MS = 120000UL; // how long the UIs show how the cooling ended

inline float brewLimit(float target) { return std::fmax(BREW_MAX_C, target + ABOVE_TARGET_C); }

inline bool tooHot(float shown, float target) { return shown > brewLimit(target); }

// A missing reading (0 or below) counts as off the target: a start then asks.
inline bool offTarget(float shown, float target) { return !(shown > 0.0f) || std::fabs(shown - target) > OFF_TARGET_C; }

inline bool coolingUseful(float shown, float target) { return tooHot(shown, target) || shown > target + COOLING_ABOVE_C; }

enum class Hold : uint8_t { None, WarmUp, TooHot };

enum class Result : uint8_t { None, Cooled, Stalled, TimedOut, TankLow, Stopped };

// How long until the boiler has fallen to a temperature, from how fast it fell over the last SAMPLES readings. It falls
// towards the room, more slowly the closer it gets; under a flush of cold water that is about straight.
class FallEstimate {
  public:
    static constexpr int SAMPLES = 13;
    static constexpr int MIN_SAMPLES = 7;
    static constexpr float ROOM_C = 25.0f;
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

  private:
    static constexpr float RISE_C = 1.0f;
    static constexpr float MIN_FALL_C = 0.5f;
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
    void start(uint32_t nowMs, float shown, float target) {
        running = true;
        result = Result::None;
        startMs = markMs = nowMs;
        mark = shown;
        goal = target;
        belowSince = 0;
        below = false;
        fall.reset();
    }

    // Call every control cycle while it runs. Returns why the run has to end, or None.
    Result update(uint32_t nowMs, float shown, bool tankLow) {
        if (!running)
            return Result::None;
        fall.add(nowMs, shown);
        if (shown > 0.0f && shown <= goal) {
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
        }
        if (nowMs - markMs >= STALL_MS)
            return finish(nowMs, Result::Stalled);
        if (nowMs - startMs >= COOLING_MAX_S * 1000UL)
            return finish(nowMs, Result::TimedOut);
        return Result::None;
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
    Result lastResult(uint32_t nowMs) const { return nowMs - endMs < RESULT_SHOWN_MS ? result : Result::None; }

    // Seconds until the target, at most what is left of COOLING_MAX_S; -1 while unknown or not running.
    int32_t secondsLeft(uint32_t nowMs) const {
        const int32_t left = running ? fall.secondsTo(goal) : FallEstimate::UNKNOWN;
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
    bool below = false;
    FallEstimate fall{500};
};

} // namespace brew_guard

#endif // BREW_GUARD_H
