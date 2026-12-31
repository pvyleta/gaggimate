#ifndef PUMP_DUTY_H
#define PUMP_DUTY_H

#include <algorithm>
#include <cmath>

// The pump is rated for 2 minutes on, 1 minute off (the owner, 2026-12-31). A cleaning or tool program with a phase longer
// than that runs it at 60 % power at most, and needs no pauses (#675). The controller sets the power itself for a pressure or
// flow target, so there the cap is a flow limit: that share of what the pump gives at full power, by its calibration.
//
// Pure, no Arduino: test/fork/test_pump_duty.
namespace pump_duty {

constexpr float kMaxRunS = 120.0f;
constexpr float kLongRunShare = 0.6f;
constexpr float kDefaultOneBarMlS = 10.2f; // DEFAULT_PUMP_MODEL_COEFFS, for a calibration that gives no flow
constexpr float kDefaultNineBarMlS = 5.5f;

inline bool longRun(bool utility, float phaseSeconds) { return utility && phaseSeconds > kMaxRunS; }

// The flow at full power, ml/s. `c` as Controller::setPumpModelCoeffs() reads it: the flow at 1 and at 9 bar and two NaN, or
// a polynomial in the pressure, highest power first. PressureController computes the same.
inline float fullFlow(const float c[4], float bar) {
    const auto line = [bar](float one, float nine) { return one + (nine - one) / 8.0f * (bar - 1.0f); };
    const float flow = std::isnan(c[2]) && std::isnan(c[3]) ? line(c[0], c[1]) : ((c[0] * bar + c[1]) * bar + c[2]) * bar + c[3];
    return std::isfinite(flow) && flow > 0.0f ? flow : std::max(0.5f, line(kDefaultOneBarMlS, kDefaultNineBarMlS));
}

// The flow limit to send for a run towards `bar`. `asked` is the program's own flow or limit, 0 for none. Below that pressure
// the pump gives more at the same power, so the share only gets smaller.
inline float cappedFlow(float asked, const float c[4], float bar) {
    const float cap = kLongRunShare * fullFlow(c, std::max(1.0f, bar));
    return asked > 0.0f ? std::min(asked, cap) : cap;
}

inline float cappedPower(float percent) { return std::min(percent, 100.0f * kLongRunShare); }

} // namespace pump_duty

#endif // PUMP_DUTY_H
