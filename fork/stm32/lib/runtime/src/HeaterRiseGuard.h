// Heater runaway check of the kind 3D-printer firmware runs (Marlin's "heating failed" watch): while the heater runs hard and
// nothing takes heat out of the boiler, the boiler's reading has to rise. A thermocouple that has come off the boiler, or
// whose wires have shorted together away from its tip, keeps reading a valid, low temperature. The PID then holds the
// heater at full power, and neither the over-temperature cut-off (MAX_SAFE_TEMP) nor the read-error count ever sees the
// boiler heat up. This check stops the heater in that case.
//
// Pure, so that the native tests include it (test/fork/test_heater_rise_guard). The controller feeds it a sample from its loop
// task every 250 ms or so and, on a trip, stops every output and reports its own error, latched until a restart. How long
// the reading may take to rise comes from the boiler's step response that the PID autotune measured, or a default without
// one (windowMsFor()). Where the numbers come from and how they compare with the boiler's measured behaviour: T-77 and
// faults-and-watchdog.md 7.
//
// What it cannot see: a sensor that still picks up part of the heat (resting loosely against the boiler, or a short close
// to it) or a constant offset: both still rise while the heater runs.
#ifndef HEATERRISEGUARD_H
#define HEATERRISEGUARD_H

#include <cmath>
#include <cstdint>

namespace heater_rise_guard {

// The heater counts as running hard from this output on, in percent. A sensor that no longer sees the boiler reads far
// below the setpoint, so the PID saturates at 100 %; holding the boiler at brew temperature takes about 7 %. At 80 % the
// boiler still warms at four fifths of its full rate, which the window's margin covers.
constexpr float kHighOutputPercent = 80.0f;
// While it runs hard, the reading has to climb this far above the lowest reading of the window, within the window.
constexpr float kMinRiseC = 3.0f;

// The window. Without a step response it is the longest one: a boiler the sensor no longer sees stays heated this long
// after the output saturates. In the model of this machine's boiler (1.5 C/s at full power) a sensor that comes off at brew
// temperature trips with the boiler at about 164 C, about 15 C below its thermal fuse (180 C).
constexpr uint32_t kMaxWindowMs = 45000;
constexpr uint32_t kDefaultWindowMs = kMaxWindowMs;
// Never shorter than this, whatever the step response says: the 0.25 C steps of the reading, the controller's filter and the
// 250 ms between samples cost the same few seconds on any machine.
constexpr uint32_t kMinWindowMs = 10000;
// With a step response the window is the dead time plus this many times the time 3 C takes at the measured full-power rate,
// and at least the dead time with a margin (kDelayMargin) plus kLagFactor times the lag: the time a reading needs to follow
// the boiler at all after the power comes on. The rate is the steepest slope of the autotune, so it errs fast, and the margin
// of three times covers that and the lower rate between 80 and 100 % output.
constexpr float kRiseTimeFactor = 3.0f;
constexpr float kDelayMargin = 1.3f;
constexpr float kLagFactor = 2.0f;

// The window for a boiler whose step response at full power has a dead time of `delayS`, a lag of `lagS` (both seconds) and a
// steepest rise of `rateCPerS`, as the PID autotune measures them. Any value that is not a finite number above 0 means no
// step response is known, and the default applies.
inline uint32_t windowMsFor(float delayS, float lagS, float rateCPerS) {
    if (!std::isfinite(delayS) || !std::isfinite(lagS) || !std::isfinite(rateCPerS) || delayS <= 0.0f || lagS <= 0.0f ||
        rateCPerS <= 0.0f)
        return kDefaultWindowMs;
    const float windowS = delayS + kRiseTimeFactor * kMinRiseC / rateCPerS;
    const float floorS = kDelayMargin * delayS + kLagFactor * lagS;
    const float ms = std::fmax(windowS, floorS) * 1000.0f;
    if (!(ms < static_cast<float>(kMaxWindowMs))) // also a NaN or an overflow
        return kMaxWindowMs;
    if (ms < static_cast<float>(kMinWindowMs))
        return kMinWindowMs;
    return static_cast<uint32_t>(ms);
}

// The window in force: the stored one, except while the heater autotunes, when it is the longest. A stored step response can
// be wrong, for example from an autotune that started on a boiler still heating, and a window too short for the boiler would
// trip in the new autotune's own power step, so the bad value could never be replaced.
constexpr uint32_t windowInForceMs(bool autotuning, uint32_t storedMs) { return autotuning ? kDefaultWindowMs : storedMs; }

// The check runs only below this reading. Above it the boiler can be near or above boiling, so it can lose heat as steam
// through the steam valve, which the controller cannot see: while steaming, the reading falls or stays flat at full
// output. Below boiling, with the pump off and the brew valve closed, nothing takes heat out of the boiler but its small
// standing loss.
constexpr float kCeilingC = 95.0f;

struct Sample {
    uint32_t nowMs;
    // The filtered boiler reading. 0 or below while the sensor is in error, which the read-error cut-off handles.
    float temperatureC;
    // The heater's output, 0 to 100 %.
    float outputPercent;
    // A setpoint above 0, or an autotune. The output keeps its last value while the heater is off, so it alone does not
    // say whether the heater runs.
    bool heaterOn;
    // The pump has power: water goes through the boiler and can cool it at full output. Without the pump no water flows,
    // whatever the valves do; steam through the manual knob is left to the ceiling below.
    bool waterDrawn;
};

// The conditions under which the reading must rise.
inline bool armed(const Sample &s) {
    return s.heaterOn && !s.waterDrawn && s.outputPercent >= kHighOutputPercent && s.temperatureC > 0.0f &&
           s.temperatureC < kCeilingC;
}

// One window at a time. It opens when the conditions start to hold, closes when they stop, and starts again from the
// current reading each time the reading has risen far enough. The rise is counted from the lowest reading in the window,
// so a reading that first goes on falling (cold water from a shot that just ended still reaching the sensor) is not held
// against the heater.
class Guard {
  public:
    // True when the heater must stop. Times are compared by difference, so the millisecond counter may wrap.
    bool update(const Sample &s) {
        if (!armed(s)) {
            watching = false;
            return false;
        }
        if (!watching) {
            open(s);
            return false;
        }
        if (s.temperatureC < lowestC)
            lowestC = s.temperatureC;
        if (s.temperatureC >= lowestC + kMinRiseC) {
            open(s);
            return false;
        }
        if (s.nowMs - startMs < windowMs_)
            return false;
        watching = false; // the controller latches the shutdown; a new window would start from scratch
        return true;
    }

    // Takes effect from the next sample, also in an open window. Values outside kMinWindowMs to kMaxWindowMs are clamped.
    void setWindowMs(uint32_t ms) { windowMs_ = ms < kMinWindowMs ? kMinWindowMs : (ms > kMaxWindowMs ? kMaxWindowMs : ms); }
    uint32_t windowMs() const { return windowMs_; }

    // For the log line on a trip: the reading the window started from and the lowest one in it.
    float windowStartC() const { return startC; }
    float windowLowestC() const { return lowestC; }
    // How long the open window has run without the rise; 0 with no window. The tests read the margin from it.
    uint32_t windowAgeMs(uint32_t nowMs) const { return watching ? nowMs - startMs : 0; }

  private:
    void open(const Sample &s) {
        watching = true;
        startMs = s.nowMs;
        startC = s.temperatureC;
        lowestC = s.temperatureC;
    }

    uint32_t windowMs_ = kDefaultWindowMs;
    bool watching = false;
    uint32_t startMs = 0;
    float startC = 0.0f;
    float lowestC = 0.0f;
};

} // namespace heater_rise_guard

#endif // HEATERRISEGUARD_H
