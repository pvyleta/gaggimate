#ifndef SWITCH_RESYNC_H
#define SWITCH_RESYNC_H

#include <stdint.h>

// A latching brew or steam switch that is already on when the controller link comes up is not a new press (L-194).
//
// The controller reports each switch's first read after its own start as a change (its DigitalInput starts in an unknown
// state), 1 to 2 s after the link comes up: it sets up its switches only after the pump's 1 s start-up count (L-157). If
// the module acted on it, a rocker left on through any controller restart (a fault, a watchdog reset, an update through
// the module) woke the module from Standby into Brew, or into Steam at about 150 C, with nobody at the machine.
// Pure, no Arduino: test/fork/test_switch_resync.
//
// - After the link comes up, a latching switch reported on within WINDOW_MS is the state the controller found at its start:
//   FOUND_ON, the caller takes the state and acts on nothing. That holds for every report of on inside the window, not only
//   the first: the controller's first read of a rocker that is on can come back off, with the on following a moment later
//   (L-T96-1), and the module cannot tell that from a flip. So inside the window an on is never a press. Off is an
//   ordinary edge, and a release starts nothing.
// - A switch found on acts again only once it has been reported off. Until then, reports of on are IGNORE. A link-up with
//   no report of the switch within WINDOW_MS ends that: the controller did not restart, so it reports on only after a flip
//   to off, whose report the link loss may have dropped.
// - After the window, a report is the owner's flip. When the link comes back without a controller restart (the module's own
//   restart, a short link loss), the controller sends nothing, so the owner's first flip after WINDOW_MS counts. A flip on
//   inside WINDOW_MS after such a link-up is taken for the initial state: flipping off and on again, after the window,
//   starts it.
// - Momentary buttons are left as they were: a button reported held at link-up is somebody pressing it.
class SwitchResync {
  public:
    static constexpr uint8_t COUNT = 3; // brew, steam, and the water switch of a dual-boiler controller
    // Two and a half times the slowest expected arrival (2 s), and short enough that the owner rarely flips a switch inside it.
    static constexpr uint32_t WINDOW_MS = 5000;

    enum class Verdict : uint8_t {
        EDGE,     // a flip, or a momentary button: act on it as before
        FOUND_ON, // on since before the link came up: take the state, act on nothing
        IGNORE,   // still on since then: wait until it has been off
    };

    // The controller link came up. The module's first link after its own start counts too.
    void linkUp(uint32_t now) {
        upAt = now;
        armed = true;
        for (bool &a : awaiting)
            a = true;
    }

    // One switch report from the controller. `latching`: the buttons are latching switches, not momentary buttons.
    Verdict classify(uint8_t index, bool on, bool latching, uint32_t now) {
        if (index >= COUNT)
            return Verdict::EDGE;
        const bool inWindow = armed && now - upAt < WINDOW_MS;
        if (awaiting[index] && !inWindow)
            foundOn[index] = false;
        awaiting[index] = false;
        if (!on || !latching) {
            foundOn[index] = false;
            return Verdict::EDGE;
        }
        if (foundOn[index])
            return Verdict::IGNORE;
        if (!inWindow)
            return Verdict::EDGE;
        foundOn[index] = true;
        return Verdict::FOUND_ON;
    }

    // Found on at a link-up and not reported off since.
    bool isFoundOn(uint8_t index) const { return index < COUNT && foundOn[index]; }

  private:
    uint32_t upAt = 0;
    bool armed = false;        // a link-up has happened
    bool awaiting[COUNT] = {}; // no report of this switch since the last link-up
    bool foundOn[COUNT] = {};
};

#endif // SWITCH_RESYNC_H
