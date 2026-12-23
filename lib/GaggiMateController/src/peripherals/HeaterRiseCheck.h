#ifndef HEATERRISECHECK_H
#define HEATERRISECHECK_H

#include <algorithm>
#include <cmath>
#include <cstdint>

// Watches that the boiler reading rises while the heater runs hard, as 3D-printer firmware does for its hotends. A
// temperature sensor that has come off the boiler, or whose leads have shorted away from the tip, keeps reading a valid low
// temperature: the PID drives the heater up, and neither the over-temperature cut-off nor the sensor error window ever sees
// the boiler heat up.
//
// While the heater is on at HIGH_OUTPUT_PERCENT or more, the pump is off and the reading is below CEILING_C, the reading has
// to climb MIN_RISE_C above its lowest value in the window before the window ends. Each time it does, a new window starts
// from the current reading; a sample where one of the conditions does not hold ends the window. Counting from the lowest
// reading lets the reading keep falling for a while after a shot, as the cold water reaches the sensor.
//
// It cannot see a sensor that still picks up part of the heat, such as one resting loosely against the boiler. It also
// only sees what the PID does with a low reading: with low gains (the DeLonghi Dedica profile's Kp of 10 is 1 % per °C)
// the output may stay below HIGH_OUTPUT_PERCENT for minutes or not reach it at all, so the check trips late or never.
class HeaterRiseCheck {
  public:
    // Holding brew temperature takes a small fraction of full power (about 7 % on a Gaggia Classic), so a PID that sits
    // this high for a whole window is chasing a reading the heater does not move. At 80 % the boiler still warms at four
    // fifths of its full-power rate, which the window's margin covers.
    static constexpr float HIGH_OUTPUT_PERCENT = 80.0f;
    // Well clear of the MAX31855's 0.25 °C steps, and a sensor hanging in the warm air next to the boiler has to keep
    // climbing to hold the heater on.
    static constexpr float MIN_RISE_C = 3.0f;
    // Above this the boiler can lose heat as steam through the steam valve, which the controller cannot see: while steaming
    // the reading falls or stays flat at full output. Below it, with the pump off, nothing but the standing loss cools it.
    static constexpr float CEILING_C = 95.0f;

    // The sensor's steps, its filter and the loop period cost a few seconds on any boiler.
    static constexpr uint32_t MIN_WINDOW_MS = 10000;
    // Also the window when the boiler's step response is unknown. A longer window lets a boiler the sensor cannot see heat
    // for longer: at 1.5 °C/s, 45 s from brew temperature ends near 165 °C.
    static constexpr uint32_t MAX_WINDOW_MS = 45000;

    struct Sample {
        uint32_t nowMs;
        float temperature;   // °C, filtered; 0 while the sensor is in error, which its own error window handles
        float outputPercent; // the heater's duty cycle, 0 while it is off
        bool pumpOn;         // water flows through the boiler and can cool it at full output
    };

    // The window for a boiler whose full-power step response has a dead time of delayS, a lag of lagS and a steepest rise of
    // rate (°C/s), as the PID autotune measures them: the dead time plus three times the time MIN_RISE_C takes at that rate,
    // and at least 1.6 times the dead time plus twice the lag, which is how long the reading takes to follow the boiler at
    // all. The autotune's rate is its steepest slope, so it errs fast; the factor of three covers that and the lower rate at
    // HIGH_OUTPUT_PERCENT. Anything that is not a positive, finite step response means unknown.
    static uint32_t windowMsFor(float delayS, float lagS, float rate) {
        if (!std::isfinite(delayS) || !std::isfinite(lagS) || !std::isfinite(rate) || delayS <= 0.0f || lagS <= 0.0f ||
            rate <= 0.0f)
            return MAX_WINDOW_MS;
        const float windowS = std::fmax(delayS + 3.0f * MIN_RISE_C / rate, 1.6f * delayS + 2.0f * lagS);
        return static_cast<uint32_t>(
            std::clamp(windowS * 1000.0f, static_cast<float>(MIN_WINDOW_MS), static_cast<float>(MAX_WINDOW_MS)));
    }

    void setWindowMs(uint32_t ms) { windowMs = ms; }
    uint32_t getWindowMs() const { return windowMs; }

    // For the rare machine where the check trips in normal use. Turning it back on starts a fresh window.
    void setEnabled(bool on) { enabled = on; }

    // True when the heater has to stop. The caller latches the stop; the check starts afresh after it.
    bool update(const Sample &s) {
        const bool armed =
            enabled && !s.pumpOn && s.outputPercent >= HIGH_OUTPUT_PERCENT && s.temperature > 0.0f && s.temperature < CEILING_C;
        if (!armed) {
            watching = false;
            return false;
        }
        if (!watching || s.temperature >= lowest + MIN_RISE_C) {
            watching = true;
            startMs = s.nowMs;
            lowest = s.temperature;
            return false;
        }
        lowest = std::fmin(lowest, s.temperature);
        if (s.nowMs - startMs < windowMs)
            return false;
        watching = false;
        return true;
    }

    // For the log line on a trip.
    float getLowestTemperature() const { return lowest; }

  private:
    uint32_t windowMs = MAX_WINDOW_MS;
    bool enabled = true;
    bool watching = false;
    uint32_t startMs = 0;
    float lowest = 0.0f;
};

#endif // HEATERRISECHECK_H
