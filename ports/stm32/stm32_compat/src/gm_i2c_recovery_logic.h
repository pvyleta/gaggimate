#pragma once
// STM32 port, T-72: when the pressure ADC's I2C bus is recovered, and the line sequence that recovers it. Kept free of the
// HAL and Arduino so that the host tests in test/test_i2c_recovery can run it; the glue that drives the pins and restarts
// the I2C controller is src/controller/stm32_pressure_guard.cpp.
//
// Why the port needs it. On the ESP32 the I2C driver resets its controller and clocks a stuck bus free when a transfer
// times out. The STM32 core does neither once it runs: a failed transfer returns an error and leaves the bus as it is
// (libraries/Wire/src/utility/twi.c), and only TwoWire::begin(), at boot, clocks the bus. A glitch that leaves the ADS1015
// holding SDA low in the middle of a byte, or the F411's I2C controller stuck busy, would fail every later transfer until a
// restart, and the pressure reading would stay frozen at its last value.
//
// The recovery is the one in NXP UM10204 (rev. 7, section 3.1.16): with the I2C controller released, clock SCL until the
// device lets go of SDA, at most nine times (a device is at most eight data bits and an acknowledge into a byte), and end
// with a STOP so that every device on the bus is idle. Like Linux's i2c_generic_scl_recovery(), SDA follows SCL half a
// clock later: the master pulls SDA low while SCL is low and lets it go while SCL is high, so each clock in which the device
// does not hold SDA ends in a STOP, and the extra clocks can never start a transfer. The caller then starts the I2C
// controller again (TwoWire end() and begin(), which reset it through RCC).
#include <stdint.h>

namespace i2c_recovery {

// Failed ADC steps in a row before a recovery. A step is one pass of ADSAdc::loop(): it fails if it counts an error (a
// register read or write that failed, or a conversion that did not finish within 10 ms). At 500 SPS (L-155) a step comes
// every 2 ms, so three take about 6 ms when the chip does not answer. On a bus held low each failed transfer first waits out
// the core's 100 ms timeout (twi.c I2C_TIMEOUT_TICK) and up to 25 ms more for the HAL's busy flag, and a step makes one or
// two transfers before its first error, so three take 0.3 to 0.5 s. A healthy bus on the owner's board showed no error in
// 400 s (L-155): three in a row are a fault, not one bad byte.
inline constexpr uint8_t FAILURES_BEFORE_RECOVERY = 3;

// The shortest time between two recoveries, and the longest. While the failures go on, each recovery doubles the wait before
// the next: 0.5, 1, 2, 4, 8 and then 16 s. The first one frees a bus that a glitch left stuck. If it does not, the chip or
// the wiring is at fault; trying again every 16 s still catches a fault that clears, and keeps the log readable, since each
// recovery logs a line. The 0.5 s also holds between episodes, so a bus that fails again at once is not reset 100 times a
// second. A delivered sample ends an episode: the next one starts from 0.5 s again.
inline constexpr uint32_t FIRST_RETRY_MS = 500;
inline constexpr uint32_t LONGEST_RETRY_MS = 16000;

// Decides, step by step, when to recover the bus. One instance, used by the ADC task only.
class Monitor {
  public:
    // Called once per ADC step. failed: the step counted an error; delivered: it produced a sample. Returns true when the
    // caller should recover the bus now; it then calls recovered().
    bool step(bool failed, bool delivered, int64_t nowUs) {
        if (delivered) {
            _failures = 0;
            _episode = 0;
        }
        if (!failed)
            return false;
        if (_failures < FAILURES_BEFORE_RECOVERY)
            ++_failures;
        if (_failures < FAILURES_BEFORE_RECOVERY)
            return false;
        return _total == 0 || nowUs - _lastUs >= static_cast<int64_t>(waitMs()) * 1000;
    }

    // The caller has recovered the bus at nowUs.
    void recovered(int64_t nowUs) {
        _failures = 0;
        _lastUs = nowUs;
        if (_episode < UINT32_MAX)
            ++_episode;
        if (_total < UINT32_MAX)
            ++_total;
    }

    // Recoveries since the last delivered sample, and since boot.
    uint32_t episodeRecoveries() const { return _episode; }
    uint32_t totalRecoveries() const { return _total; }

    // How long after the latest recovery the next one may come, in ms.
    uint32_t waitMs() const {
        uint32_t wait = FIRST_RETRY_MS;
        for (uint32_t i = 1; i < _episode && wait < LONGEST_RETRY_MS; ++i)
            wait *= 2;
        return wait < LONGEST_RETRY_MS ? wait : LONGEST_RETRY_MS;
    }

  private:
    uint8_t _failures = 0;
    uint32_t _episode = 0;
    uint32_t _total = 0;
    int64_t _lastUs = 0;
};

// At most this many clocks, as UM10204 says.
inline constexpr uint8_t MAX_CLOCKS = 9;

// How many half clocks to wait for SCL to rise after it is let go: a device may hold it low for a while (clock stretching;
// the ADS1015 does not). 100 half clocks are 0.5 ms at the 100 kHz the glue clocks at. Longer, and SCL is stuck low, which
// no clocking from this side can fix.
inline constexpr uint16_t SCL_RISE_HALF_CLOCKS = 100;

struct Result {
    uint8_t clocks = 0;   // clocks sent
    bool sclHigh = true;  // false: SCL stayed low, nothing could be done
    bool sdaHigh = false; // SDA is high at the end: the bus is idle
};

// The lines, as the glue gives them to clockFree(): open drain, so letting a line go leaves it to the pull-up and a device.
//   bool sda(), bool scl()              the level on each line
//   void setSda(bool), void setScl(bool)  true lets the line go, false pulls it low
//   void halfClock()                    waits half a clock
template <class Lines> bool waitSclHigh(Lines &lines) {
    for (uint16_t i = 0; i < SCL_RISE_HALF_CLOCKS; ++i) {
        if (lines.scl())
            return true;
        lines.halfClock();
    }
    return lines.scl();
}

// Clocks the bus free and leaves it idle (both lines let go). Expects both lines let go on entry.
template <class Lines> Result clockFree(Lines &lines) {
    Result result;
    lines.setSda(true);
    lines.setScl(true);
    lines.halfClock();
    while (result.clocks < MAX_CLOCKS) {
        if (!waitSclHigh(lines)) {
            result.sclHigh = false;
            break;
        }
        lines.setScl(false);
        lines.halfClock();
        lines.setSda(false); // SDA changes only while SCL is low, so this starts nothing
        lines.halfClock();
        lines.setScl(true);
        if (!waitSclHigh(lines)) {
            result.sclHigh = false;
            break;
        }
        lines.halfClock();
        lines.setSda(true); // with SCL high: a STOP, unless the device still holds SDA low
        lines.halfClock();
        ++result.clocks;
        if (lines.sda())
            break;
    }
    lines.setSda(true);
    lines.setScl(true);
    result.sdaHigh = lines.sda();
    return result;
}

} // namespace i2c_recovery
