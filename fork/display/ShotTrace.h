#ifndef SHOT_TRACE_H
#define SHOT_TRACE_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <display/core/constants.h>
#include <vector>

// What the wide display keeps of the running shot for its summary and graph (#385): a bounded list of samples. When
// the list is full, every second sample goes and the spacing doubles, so a shot of any length fits in kMaxSamples.
namespace shot_trace {

struct Sample {
    uint32_t tMs; // since the shot started
    float pressure;
    float flow;
    float weight;
    float temp;
};

constexpr size_t kMaxSamples = 240;
constexpr uint32_t kFirstSpacingMs = 250;

class Trace {
  public:
    void start() {
        _samples.clear();
        _samples.reserve(kMaxSamples);
        _spacingMs = kFirstSpacingMs;
        _peakPressure = 0.0f;
    }

    void add(const Sample &s) {
        _peakPressure = std::max(_peakPressure, s.pressure);
        if (!_samples.empty() && s.tMs < _samples.back().tMs + _spacingMs) {
            _samples.back().weight = s.weight; // the latest weight still counts for the summary
            return;
        }
        if (_samples.size() == kMaxSamples) {
            for (size_t i = 0; i < kMaxSamples / 2; i++)
                _samples[i] = _samples[i * 2];
            _samples.resize(kMaxSamples / 2);
            _spacingMs *= 2;
        }
        _samples.push_back(s);
    }

    const std::vector<Sample> &samples() const { return _samples; }
    float peakPressure() const { return _peakPressure; }
    uint32_t spacingMs() const { return _spacingMs; }
    float maxWeight() const {
        float m = 0.0f;
        for (const auto &s : _samples)
            m = std::max(m, s.weight);
        return m;
    }

  private:
    std::vector<Sample> _samples;
    uint32_t _spacingMs = kFirstSpacingMs;
    float _peakPressure = 0.0f;
};

// How full the cup is drawn: the weight against the target, else the time against the profile's length.
inline float fill(float weight, float targetWeight, float elapsedS, float totalS) {
    float f = 0.0f;
    if (targetWeight > 0.0f)
        f = weight / targetWeight;
    else if (totalS > 0.0f)
        f = elapsedS / totalS;
    return std::min(1.0f, std::max(0.0f, f));
}

// How long a profile's phase is drawn in its plan. A profile file may hold any number: a negative one, or none at all,
// counts as 0, and a phase ends at the longest shot, so the plan never holds up the display.
inline uint32_t planLengthMs(float durationS) {
    if (!(durationS > 0.0f))
        return 0;
    return static_cast<uint32_t>(std::min(durationS * 1000.0f, static_cast<float>(BREW_MAX_DURATION_MS)));
}

// The brew ratio, 1:N, as the summary shows it; 0 when the dose is unknown.
inline float ratio(float weight, float dose) { return dose > 0.0f && weight > 0.0f ? weight / dose : 0.0f; }

} // namespace shot_trace

#endif // SHOT_TRACE_H
