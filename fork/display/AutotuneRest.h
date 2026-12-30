#ifndef AUTOTUNE_REST_H
#define AUTOTUNE_REST_H

#include <stdint.h>

// Holds a PID autotune back until the boiler is at rest. The autotune measures the boiler's dead time from the moment it
// turns the heater on. Heat that the boiler got shortly before, or cold water that a flush drew into it, is still on its way
// to the sensor then, and its arrival reads as the reaction: a dead time of 1 to 6 s in place of about 9 s. The PID gains and
// the controller's heater-rise window (heater_rise_guard::windowMsFor()) both follow from it, and the window comes out so
// short that a healthy cold heat-up trips the check (#429). So the module sends the autotune only once the controller has
// reported heater and pump at 0 for REST_MS.
// Pure, no Arduino: test/fork/test_autotune_rest runs it with the real autotune against models of the boiler.
//
// - The rest counts from the last report with the heater or the pump on, also before the request: a machine that has been in
//   Standby for a minute starts the autotune at once. A lost link leaves unknown what the heater did, so it counts anew.
// - The caller drops a waiting autotune on every change of mode. A controller error and a link loss end in Standby and so
//   are changes of mode too, and the web UI's Cancel asks for Standby again to call the autotune off.
// - It never waits past LIMIT_MS: in Standby the heater reads 0 within a second, so a rest that has not come by then means
//   that no reports arrive or that something else heats. Starting anyway would measure what this class is there to avoid.
class AutotuneRest {
  public:
    // The dead time plus five lags of the slowest boiler the fork knows, 14 s and 8.5 s (ProfileBoilerStep.h), is 56.5 s.
    static constexpr uint32_t REST_MS = 60000;
    static constexpr uint32_t LIMIT_MS = 120000;

    struct Request {
        int testTime;
        int samples;
        int heaterWattage;
    };

    enum class Step : uint8_t {
        Nothing, // no autotune waits, or the boiler is not at rest yet
        Start,   // send the request to the controller now
        GiveUp,  // the rest did not come: the autotune failed
    };

    // Every sensor report of the controller: the heater's and the pump's power, 0 while off.
    void report(float heaterPower, float pumpPower, uint32_t now) {
        const bool off = heaterPower <= 0.0f && pumpPower <= 0.0f; // false for a NaN
        if (off && !resting)
            restingSince = now;
        resting = off;
    }

    void linkLost() { resting = false; }

    void request(const Request &r, uint32_t now) {
        pending = r;
        requestedAt = now;
        waiting = true;
    }

    bool isWaiting() const { return waiting; }

    // True if an autotune was waiting.
    bool drop() {
        const bool was = waiting;
        waiting = false;
        return was;
    }

    // Polled. Start and GiveUp come once for each request; `out` is set with Start. The counter of `now` may wrap.
    Step poll(uint32_t now, Request &out) {
        if (!waiting)
            return Step::Nothing;
        if (resting && now - restingSince >= REST_MS) {
            waiting = false;
            out = pending;
            return Step::Start;
        }
        if (now - requestedAt < LIMIT_MS)
            return Step::Nothing;
        waiting = false;
        return Step::GiveUp;
    }

  private:
    Request pending{};
    bool waiting = false;
    uint32_t requestedAt = 0;
    bool resting = false;
    uint32_t restingSince = 0;
};

#endif // AUTOTUNE_REST_H
