// The latch hold: while a latched error stands (an over-temperature or the zero-cross fault), no output may be on. Pure, so
// that the native tests include it (test/fork/test_heater_rise_guard); the STM32 build asks on every loop pass
// (GmControllerHooks::holdLatch()).
#ifndef LATCHHOLD_H
#define LATCHHOLD_H

namespace latch_hold {

// What the controller last told its outputs.
struct Outputs {
    bool heaterOn; // a setpoint above 0 or an autotune, on either boiler
    bool waterOn;  // pump power above 0, or the brew, refill or hot-water valve open
};

// The temperature shutdown latches an error, and from then on the control handlers refuse every command. But a handler runs
// on another task at the same priority: one that passed its error check just before a trip can still write its command after
// the stop, and turn the heater, pump or valve back on. The shutdown itself returns at once while the error is latched, so a
// later trip would not undo that. The controller therefore checks this on every loop pass and stops the outputs again.
inline bool outputsBackOnWhileLatched(bool latched, const Outputs &o) { return latched && (o.heaterOn || o.waterOn); }

} // namespace latch_hold

#endif // LATCHHOLD_H
