#ifndef WARM_UP_H
#define WARM_UP_H

#include <cstdint>

// When the machine counts as warm, for the wide display's warm-up screen (#384): the boiler reaching its target is not
// enough, the brass group head takes 15 to 20 minutes from cold. Until the model of #380 exists, warm means the boiler
// has held its target for a fixed time. A boiler already hot when the display starts (a restart, a wake from a short
// standby) needs no hold. Pure, no Arduino: test/fork/test_warm_up.
namespace warm_up {

constexpr float kBandC = 1.5f;                  // at most this below the target, or above it, counts as at target
constexpr uint32_t kHoldMs = 10u * 60u * 1000u; // at target this long: the group is warm
constexpr float kAlreadyWarmC = 80.0f;          // a boiler at least this hot at the start skips the hold
constexpr uint32_t kIdleMs = 60u * 1000u;       // drinks shown on a touch go back to the number after this
constexpr float kColdC = 25.0f;                 // where the progress line and the colour start

enum class Phase : uint8_t { Heating, Holding, Warm };

class Tracker {
  public:
    explicit Tracker(uint32_t holdMs = kHoldMs) : _holdMs(holdMs) {}

    // Forget everything: the boiler went to standby.
    void reset() { *this = Tracker(_holdMs); }

    void update(uint32_t nowMs, float tempC, float targetC) {
        if (tempC <= 0.0f)
            return; // no reading from the controller yet: the first one decides whether the hold is skipped
        if (!_started) {
            _started = true;
            _startC = tempC;
            _skipHold = tempC >= kAlreadyWarmC;
        }
        _tempC = tempC;
        _targetC = targetC;
        if (_phase == Phase::Warm)
            return; // a dip after a shot or a new target does not make the machine cold again
        if (tempC < targetC - kBandC) {
            _phase = Phase::Heating;
            return;
        }
        if (_skipHold) {
            _phase = Phase::Warm;
            return;
        }
        if (_phase != Phase::Holding) {
            _phase = Phase::Holding;
            _holdStartMs = nowMs;
        }
        if (nowMs - _holdStartMs >= _holdMs)
            _phase = Phase::Warm;
    }

    Phase phase() const { return _phase; }
    bool warm() const { return _phase == Phase::Warm; }

    // 0..1 for the progress line: the first half while the boiler heats, the second while the group warms.
    float progress(uint32_t nowMs) const {
        if (_phase == Phase::Warm)
            return 1.0f;
        if (_phase == Phase::Holding)
            return 0.5f + 0.5f * static_cast<float>(nowMs - _holdStartMs) / static_cast<float>(_holdMs);
        const float span = _targetC - _startC;
        const float f = span > 0.5f ? (_tempC - _startC) / span : 0.0f;
        return 0.5f * (f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f);
    }

    // What is left of the hold, for the "6:20" at the start of the home's bar; 0 outside it.
    uint32_t remainingMs(uint32_t nowMs) const {
        if (_phase != Phase::Holding)
            return 0;
        const uint32_t done = nowMs - _holdStartMs;
        return done >= _holdMs ? 0 : _holdMs - done;
    }

  private:
    uint32_t _holdMs;
    bool _started = false;
    bool _skipHold = false;
    Phase _phase = Phase::Heating;
    float _startC = 0.0f;
    float _tempC = 0.0f;
    float _targetC = 0.0f;
    uint32_t _holdStartMs = 0;
};

// The home screen shows the big number while the machine warms, unless someone touched it in the last minute.
inline bool showNumber(bool warm, uint32_t nowMs, uint32_t lastTouchMs, bool touched) {
    return !warm && !(touched && nowMs - lastTouchMs < kIdleMs);
}

// 0..1 along the warm-up colour, blue when cold to amber at the target.
inline float colourFraction(float tempC, float targetC) {
    const float span = targetC - kColdC;
    const float f = span > 0.5f ? (tempC - kColdC) / span : 1.0f;
    return f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
}

} // namespace warm_up

#endif // WARM_UP_H
