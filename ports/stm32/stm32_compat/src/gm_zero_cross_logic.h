#pragma once
// STM32 port: the decisions of the zero-cross watchdog of the pump's gate (gm_zero_cross.h, src/controller/stm32_zero_cross.cpp),
// kept free of Arduino and FreeRTOS so that the host tests in test/test_zero_cross can run them. Times are milliseconds from
// millis(), which wraps every 49.7 days.
//
// The pump's dimming library (PSM) writes the gate pin, the LED of the optotriac that fires the pump's triac, only in the
// zero-cross interrupt, and the pin keeps that level until the next edge. If the edges stop while the pin is high and mains
// still reaches the triac (a failed optocoupler or resistor in the detector, an open joint on PA0), the pump runs at full
// power, and nothing that "switches the pump off" changes the pin: each only sets the level PSM would apply at the next edge.
// Gaggiuino's PSM ended every gate pulse 5 or 6 ms after its edge with a hardware timer; GaggiMate's PSM has no such timer
// (L-196; docs/fork/STM32-PORT.md section 16).
//
// This is a missing-pulse detector. Every edge PSM accepts restarts it, and the 1 ms system tick checks it:
// - The zero-cross is lost once an edge has been seen and none came for more than EDGE_TIMEOUT_MS. It stays lost until the next
//   edge, so the clock's wrap cannot make an old edge look recent.
// - A tick that finds the gate high while the zero-cross is lost, or before any edge was seen, cuts it (drives it low).
// - A fault is raised once, and latches until the controller restarts, when the gate was high while lost or before any edge, or
//   when the pump is asked to run (a PSM level above 0) while lost after mains had been seen: two edges no more than
//   EDGE_TIMEOUT_MS apart. While latched, each edge tells the caller to set PSM's level to 0 before PSM decides, so the gate
//   cannot come on again, and a tick that still finds it high cuts it.
// - Before mains has been seen (no mains at boot, as on the bench) asking for the pump is no fault: PSM cannot raise the gate
//   without an edge, so the pump stays off, as it always has. A single stray edge does not count as mains: the BlackPill sim
//   gives one as PSM attaches its interrupt, and noise could on the bench.
#include <stdint.h>

namespace zero_cross {

// The detector on this board gives an edge every half-cycle: about 10 ms at 50 Hz, 8.3 ms at 60 Hz (L-180). 25 ms trips
// once two edges in a row are missing at 50 Hz, and two or three at 60 Hz, never on a single missing edge. With the tick's
// 1 ms steps the gate is cut 26 to 27 ms after the last edge.
inline constexpr uint32_t EDGE_TIMEOUT_MS = 25;

// True if more than `limit` ms have passed from `since` to `now`. Signed, so that millis() wrapping does not matter.
constexpr bool olderThan(uint32_t now, uint32_t since, uint32_t limit) {
    return static_cast<int32_t>(now - since) > static_cast<int32_t>(limit);
}

struct TickResult {
    bool cutGate = false; // drive the gate low now
    bool fault = false;   // this tick raised the fault: report it; set at most once
};

// What a fault saw, for its log line.
struct Trip {
    bool gateHigh = false;    // the gate was high
    bool demand = false;      // the pump was asked to run
    bool edgeSeen = false;    // an edge had been seen since boot
    uint32_t sinceEdgeMs = 0; // from the last edge to the fault, if one had been seen
};

class Watchdog {
  public:
    // At each edge PSM accepts, before PSM decides the gate. True while a fault is latched: the caller then sets PSM's level to
    // 0, so that the decision at this edge leaves the gate off.
    bool edge(uint32_t now) {
        if (_seen && !_lost && !olderThan(now, _lastEdge, EDGE_TIMEOUT_MS))
            _mainsSeen = true;
        _lastEdge = now;
        _seen = true;
        _lost = false;
        return _latched;
    }

    // Every tick. gateHigh: the gate pin's output level. demand: the pump's PSM level is above 0.
    TickResult tick(uint32_t now, bool gateHigh, bool demand) {
        if (_seen && !_lost && olderThan(now, _lastEdge, EDGE_TIMEOUT_MS))
            _lost = true;
        const bool noSync = _lost || !_seen;
        TickResult result;
        result.cutGate = gateHigh && (noSync || _latched);
        if (!_latched && ((gateHigh && noSync) || (demand && _lost && _mainsSeen))) {
            _latched = true;
            _trip.gateHigh = gateHigh;
            _trip.demand = demand;
            _trip.edgeSeen = _seen;
            _trip.sinceEdgeMs = _seen ? now - _lastEdge : 0;
            result.fault = true;
        }
        return result;
    }

    bool latched() const { return _latched; }
    bool lost() const { return _lost; }
    bool mainsSeen() const { return _mainsSeen; }
    const Trip &trip() const { return _trip; }

  private:
    uint32_t _lastEdge = 0;
    bool _seen = false;
    bool _lost = false;
    bool _mainsSeen = false;
    bool _latched = false;
    Trip _trip;
};

} // namespace zero_cross
