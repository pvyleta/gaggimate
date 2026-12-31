#ifndef WARM_UP_H
#define WARM_UP_H

#include <cstdint>

// When the wide display's warm-up number gives way to the drinks (#384): once the boiler is at its target and shots
// are allowed, so after a boost (#380) only once it is back down (Petr, 2026-12-24). Whether the group is warm too is
// the module's own judgement (Controller's group status), not this. Pure, no Arduino: test/fork/test_warm_up.
namespace warm_up {

constexpr float kBandC = 1.5f;            // at most this below the target, or above it, counts as at target
constexpr uint32_t kIdleMs = 60u * 1000u; // drinks shown on a touch go back to the number after this
constexpr float kColdC = 25.0f;           // where the progress line and the colour start
constexpr float kHotC = 122.0f;           // a boost's peak: the far end of the hot colour
constexpr uint32_t kRateMs = 30u * 1000u; // the rise is measured over this
constexpr float kMinRateCs = 0.02f;       // slower than this, no estimate

enum class Phase : uint8_t { Heating, Warm };

class Tracker {
  public:
    // held: shots are held (a boost, or its coast back down). standby: forget everything. The target is 0 then, which
    // any boiler is above, so it must not count as reached. The mode decides, not the target: a profile's may be 0 too.
    void update(uint32_t nowMs, float tempC, float targetC, bool held = false, bool standby = false) {
        if (standby) {
            *this = Tracker();
            return;
        }
        if (tempC <= 0.0f)
            return; // no reading from the controller yet
        if (!_started) {
            _started = true;
            _startC = tempC;
            _sampleC = tempC;
            _sampleMs = nowMs;
        }
        _tempC = tempC;
        _targetC = targetC;
        if (nowMs - _sampleMs >= kRateMs) {
            _rateCs = (tempC - _sampleC) * 1000.0f / static_cast<float>(nowMs - _sampleMs);
            _sampleC = tempC;
            _sampleMs = nowMs;
        }
        if (_phase == Phase::Warm)
            return; // a dip after a shot or a new target does not make the machine cold again
        if (!held && tempC >= targetC - kBandC)
            _phase = Phase::Warm;
    }

    Phase phase() const { return _phase; }
    bool warm() const { return _phase == Phase::Warm; }

    // 0..1 for the progress line, from the first reading to the target.
    float progress() const {
        if (_phase == Phase::Warm)
            return 1.0f;
        const float span = _targetC - _startC;
        const float f = span > 0.5f ? (_tempC - _startC) / span : 0.0f;
        return f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
    }

    // Seconds until the target at the rise of the last half minute; 0 when there is no estimate (not rising, already
    // there, or no rise measured yet). Near the target the rise slows, so this errs short.
    uint32_t secondsToTarget() const {
        const float left = _targetC - kBandC - _tempC;
        if (_phase == Phase::Warm || left <= 0.0f || _rateCs < kMinRateCs)
            return 0;
        return static_cast<uint32_t>(left / _rateCs + 0.5f);
    }

  private:
    bool _started = false;
    Phase _phase = Phase::Heating;
    float _startC = 0.0f;
    float _tempC = 0.0f;
    float _targetC = 0.0f;
    float _sampleC = 0.0f;
    uint32_t _sampleMs = 0;
    float _rateCs = 0.0f;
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

// 0..1 above the target, amber at the target to dark red-orange at a boost's peak.
inline float hotFraction(float tempC, float targetC) {
    const float span = kHotC - targetC;
    const float f = span > 0.5f ? (tempC - targetC) / span : 0.0f;
    return f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
}

} // namespace warm_up

#endif // WARM_UP_H
