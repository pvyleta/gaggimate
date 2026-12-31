// The latch hold: while an error stands that makes the controller refuse commands (an over-temperature, the zero-cross fault,
// the heater-rise trip or the pressure sensor error), no output may be on. Pure, so that the native tests include it
// (test/fork/test_latch_hold); the STM32 build asks on every loop pass (GmControllerHooks::holdLatch()), and latches the
// zero-cross fault and the heater-rise trip with latchUnlessLatched() (GmControllerHooks::zeroCrossShutdown(),
// heaterRiseShutdown()).
#ifndef LATCHHOLD_H
#define LATCHHOLD_H

#include <GaggiMateComm.h>
#include <stddef.h>

namespace latch_hold {

// What the controller last told its outputs.
struct Outputs {
    bool heaterOn; // a setpoint above 0 or an autotune, on either boiler
    bool waterOn;  // pump power above 0 or a pressure or flow target, or the brew, refill or hot-water valve open
    bool relayOn;  // the alt relay
};

// The same, as the controller's objects report it. An output the board does not have is left at 0 or false.
struct Commanded {
    float heaterSetpoint; // the brew boiler
    bool heaterAutotuning;
    float heater2Setpoint; // the steam boiler of a dual-boiler config
    bool heater2Autotuning;
    float pumpPower;
    bool pumpHasTarget; // a pressure or flow target: the pump runs on it as soon as it has a pressure reading
    bool valveOpen;     // the brew valve
    bool refillOpen;    // dual boiler: the steam boiler's refill valve
    bool auxOpen;       // dual boiler: the hot-water valve
    bool altOn;         // single boiler: the alt relay (SSR2), a grinder by default; a dual boiler's steam heater has its pin
};

inline Outputs outputsOf(const Commanded &c) {
    Outputs o{};
    o.heaterOn = c.heaterSetpoint > 0.0f || c.heaterAutotuning || c.heater2Setpoint > 0.0f || c.heater2Autotuning;
    o.waterOn = c.pumpPower > 0.0f || c.pumpHasTarget || c.valveOpen || c.refillOpen || c.auxOpen;
    o.relayOn = c.altOn;
    return o;
}

// The errors that stand until the controller restarts: the over-temperature shutdown, the zero-cross fault and the
// heater-rise trip.
inline bool latchesUntilRestart(size_t error) {
    return error == static_cast<size_t>(ERROR_CODE_RUNAWAY) || error == static_cast<size_t>(ERROR_CODE_ZERO_CROSS) ||
           error == static_cast<size_t>(ERROR_CODE_HEATER_RISE);
}

// The errors the hold acts on: those that latch, and the pressure sensor error, which clears by itself. While any of them
// stands the control handlers refuse every command, so an output found on can only be a command that passed its error check
// just before the error was set, and stopping it again takes nothing from the user. ERROR_CODE_TIMEOUT is not here: while
// the link stays lost, GaggiMateController::loop() calls handlePingTimeout(), which stops the outputs itself on every pass,
// and the module's next message clears it before its command is applied.
inline bool isHeld(size_t error) {
    return latchesUntilRestart(error) || error == static_cast<size_t>(ERROR_CODE_PRESSURE_SENSOR);
}

// The control handlers run on another task at the same priority: one that passed its error check just before a stop can
// still write its command after it, and turn the heater, pump, valve or alt relay back on. The shutdowns do not undo that (the
// temperature shutdown returns at once while its error stands, and every later command is refused). The controller
// therefore checks this on every loop pass and stops the outputs again.
inline bool outputsBackOnWhileLatched(bool latched, const Outputs &o) {
    return latched && (o.heaterOn || o.waterOn || o.relayOn);
}

// Sets `error` to `fault` unless an error that latches until a restart already stands, which stays the one reported. Any
// other error (none, the link timeout, the pressure sensor error) is replaced. One compare-and-set, tried again from the
// value it found when another task changed the error in between, so that a temperature shutdown latched at the same moment
// is never overwritten. True if it set the fault.
template <typename Error> bool latchUnlessLatched(Error &error, size_t fault) {
    size_t current = error.load();
    for (;;) {
        if (latchesUntilRestart(current))
            return false;
        if (error.compare_exchange_strong(current, fault))
            return true;
        // compare_exchange_strong() left the value it found in `current`: decide again on that.
    }
}

// Sends `sent`, a change of `error` the caller has just stored, then the current error for as long as it is not the one
// last sent. A fault that another task latches between the store and the send reports itself first, and the older value
// sent after it would clear it on the display. One latched after the last load here reports itself after this.
template <typename Error, typename Send> void reportChange(const Error &error, size_t sent, Send send) {
    send(sent);
    for (size_t current = error.load(); current != sent; current = error.load()) {
        send(current);
        sent = current;
    }
}

} // namespace latch_hold

#endif // LATCHHOLD_H
