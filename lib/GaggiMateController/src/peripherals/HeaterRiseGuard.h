// Heater runaway check of the kind 3D-printer firmware runs (Marlin's "heating failed" watch): while the heater runs hard and
// nothing takes heat out of the boiler, the boiler's reading has to rise. A thermocouple that has come off the boiler, or
// whose wires have shorted together away from its tip, keeps reading a valid, low temperature. The PID then holds the
// heater at full power, and neither the over-temperature cut-off (MAX_SAFE_TEMP) nor the read-error count ever sees the
// boiler heat up. This check stops the heater in that case.
//
// Pure, so that the native tests include it (test/test_heater_rise_guard). The controller feeds it a sample from its loop
// task every 250 ms or so and, on a trip, ends in the same shutdown as an over-temperature. Where the numbers come from and
// how they compare with the boiler's measured behaviour: T-77 in TASKS.md and its LEDGER entry.
//
// What it cannot see: a sensor that still picks up part of the heat (one that rests loosely against the boiler, or a short
// close to it) and a reading that is off by a constant. Both still rise while the heater runs.
#ifndef HEATERRISEGUARD_H
#define HEATERRISEGUARD_H

#include <cstdint>

namespace heater_rise_guard {

// The heater counts as running hard from this output on, in percent. A sensor that no longer sees the boiler reads far
// below the setpoint, so the PID saturates at 100 %; holding the boiler at brew temperature takes about 7 %.
constexpr float kHighOutputPercent = 90.0f;
// While it runs hard, the reading has to climb this far above the lowest reading of the window...
constexpr float kMinRiseC = 3.0f;
// ...within this time. At full power the boiler warms about 1.5 C/s after about 9 s of dead time, so 3 C is reached in
// about 15 s from cold or right after a shot. A boiler the sensor no longer sees stays heated for this long after the
// output saturates: about 45 C more, which is about as far as Steam mode takes the boiler on purpose.
constexpr uint32_t kWindowMs = 30000;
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
    // The pump has power or the brew valve is open: water goes through the boiler and can cool it at full output.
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
        if (s.nowMs - startMs < kWindowMs)
            return false;
        watching = false; // the controller latches the shutdown; a new window would start from scratch
        return true;
    }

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

    bool watching = false;
    uint32_t startMs = 0;
    float startC = 0.0f;
    float lowestC = 0.0f;
};

// What the controller last told its outputs, for the latch check below.
struct Outputs {
    bool heaterOn; // a setpoint above 0 or an autotune, on either boiler
    bool waterOn;  // pump power above 0, or the brew, refill or hot-water valve open
};

// The temperature shutdown latches an error, and from then on the control handlers refuse every command. But a handler runs
// on another task at the same priority: one that passed its error check just before a trip can still write its command after
// the stop, and turn the heater, pump or valve back on. The shutdown itself returns at once while the error is latched, so a
// later trip would not undo that. The controller therefore checks this on every loop pass and stops the outputs again.
inline bool outputsBackOnWhileLatched(bool latched, const Outputs &o) { return latched && (o.heaterOn || o.waterOn); }

} // namespace heater_rise_guard

#endif // HEATERRISEGUARD_H
