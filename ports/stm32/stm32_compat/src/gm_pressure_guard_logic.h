#pragma once
// STM32 port, T-72: when the pressure reading counts as stale, and when the controller raises and clears its pressure sensor
// error. Kept free of FreeRTOS and Arduino so that the host tests in test/test_pressure_guard can run it; the glue is
// src/controller/stm32_pressure_guard.cpp, and the hooks are in PressureSensor, DimmedPump and GaggiMateController.
//
// Upstream's code keeps the last pressure when no new sample comes (PressureSensor::consumeAverage(), DimmedPump::loop()),
// and the pressure controller regulates on it. While the ADC answers that is right: a control pass may see no new sample now
// and then. When it stops answering (a stuck bus, a dead chip, a broken wire), the reading freezes, the web UI shows it as
// live, and a shot with a pressure target is regulated on it: frozen below the target, the pump is driven harder for the
// whole shot, and only the machine's over-pressure valve limits it. So, on this port:
//   - stale after STALE_MS without a sample: the controller reports 0 bar instead of the frozen value, and a pump with a
//     pressure or flow target is held off (DimmedPump), since neither can be regulated without a reading;
//   - stale for FAULT_MS while the pump has such a target: the controller stops its outputs and reports
//     ERROR_CODE_PRESSURE_SENSOR to the module, which ends the shot and shows the error;
//   - samples again for CLEAR_MS without a gap: the error clears by itself, and the module can brew again (decide() below).
#include <stdint.h>

namespace pressure_guard {

// The ADC delivers a pressure sample every 2 ms (500 SPS, L-155; at most 125 us late at idle, L-155), and the pump's control
// pass consumes them every 16 or 17 ms (60 Hz). 100 ms without one is 50 samples missed and six control passes without a new
// reading: far outside the normal timing. It is also short against how fast the pressure moves: a pump of about 10 ml/s into
// a closed basket of about 1 ml/bar (the sim's plant, L-193) raises it by about 10 bar/s, so regulating on the last reading
// for 100 ms is off by about a bar at the worst, and a frozen value goes no further.
inline constexpr uint32_t STALE_MS = 100;

// How long the pump may stay held off before the shot is ended with an error. Long enough for the first bus recovery to
// bring the samples back (gm_i2c_recovery_logic.h: on a stuck bus three failed steps, four transfers of up to about 125 ms
// at most, then the recovery, about 0.5 s), so a glitch it fixes costs a pause, not the shot; short against a shot (25 to
// 30 s), and the pump is held off from STALE_MS on anyway.
inline constexpr uint32_t FAULT_MS = 1000;

// How long the samples must come without a gap before the error clears. Each change of the error puts the module in Standby,
// so a bus that fails and recovers by turns must not flip it; 1 s is 500 samples and at least two recovery intervals.
inline constexpr uint32_t CLEAR_MS = 1000;

// Tracks the pressure samples. One instance; the glue serialises access (the ADC task writes, the pump and loop tasks read).
class Freshness {
  public:
    // Arms the check: from now on a sample is due within STALE_MS. Before this nothing counts as stale.
    void start(int64_t nowUs) {
        _started = true;
        _sampled = false;
        _lastUs = nowUs;
        _sinceUs = nowUs;
    }

    // A valid sample arrived. A gap of more than STALE_MS before it starts a new run of samples. Returns the length of that
    // gap in us, or 0 if the sample came in time. The first sample after start() returns 0 even when it was late: the ADC
    // takes about 100 ms to start (ADSAdc::setup()), and that is no outage worth a log line.
    int64_t sample(int64_t nowUs) {
        if (!_started)
            start(nowUs);
        const int64_t gap = nowUs - _lastUs;
        const bool first = !_sampled;
        _sampled = true;
        _lastUs = nowUs;
        if (gap <= static_cast<int64_t>(STALE_MS) * 1000)
            return 0;
        _sinceUs = nowUs;
        return first ? 0 : gap;
    }

    // No sample for more than `ms`.
    bool staleFor(int64_t nowUs, uint32_t ms) const { return _started && nowUs - _lastUs > static_cast<int64_t>(ms) * 1000; }
    bool stale(int64_t nowUs) const { return staleFor(nowUs, STALE_MS); }

    // Not stale, and the samples have come without a gap for at least `ms`.
    bool freshFor(int64_t nowUs, uint32_t ms) const {
        return _started && !stale(nowUs) && nowUs - _sinceUs >= static_cast<int64_t>(ms) * 1000;
    }

    // Time since the last sample (since start() before the first), in us; 0 before start().
    int64_t ageUs(int64_t nowUs) const { return _started ? nowUs - _lastUs : 0; }

  private:
    bool _started = false;
    bool _sampled = false;
    int64_t _lastUs = 0;
    int64_t _sinceUs = 0;
};

enum class Action : uint8_t { NONE, RAISE, CLEAR };

// The pressure sensor error, decided on every pass of the loop task (every 250 ms). raised: the controller's error is the
// pressure sensor error now; the controller keeps that state, so that a thermal runaway, which overrides it, is never
// cleared from here. regulating: the pump has a pressure or flow target (DimmedPump::regulatesOnPressure()).
constexpr Action decide(int64_t nowUs, const Freshness &freshness, bool regulating, bool raised) {
    if (!raised)
        return regulating && freshness.staleFor(nowUs, FAULT_MS) ? Action::RAISE : Action::NONE;
    return freshness.freshFor(nowUs, CLEAR_MS) ? Action::CLEAR : Action::NONE;
}

} // namespace pressure_guard
