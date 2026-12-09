#ifndef SWITCH_RESYNC_H
#define SWITCH_RESYNC_H

#include <stdint.h>

// T-69: a latching brew or steam switch that is already on when the controller link comes up is not a new press.
//
// The controller reports each switch's first read after its own start as a change (its DigitalInput starts in an unknown
// state). That report arrives 1 to 2 s after the link comes up, because the controller sets up its switches only after its
// pump's 1 s start-up count (L-157). So after any controller restart (a fault, the task watchdog, a brown-out, an update
// through the module) a rocker left on arrived as a press, and the module woke from Standby into Brew, or into Steam at about
// 150 C, with nobody at the machine. Gaggiuino ignored a brew switch that was on at its start until it had been off once.
// This does the same on the module, which knows when the link comes up. Pure, no Arduino: test/test_switch_resync.
//
// - After the link comes up, each switch's first report within WINDOW_MS is the state the controller found at its start.
//   On is FOUND_ON: the caller takes the state and acts on nothing. Off is an ordinary edge, and a release starts nothing.
// - A switch found on acts again only once it has been reported off. Until then, reports of on are IGNORE. A link-up with
//   no report of the switch within WINDOW_MS ends that: the controller did not restart, so it reports on only after a flip
//   to off, whose report the link loss may have dropped.
// - A later report, or a second one, is the owner's flip. When the link comes back without a controller restart (the
//   module's own restart, a short link loss), the controller sends nothing, so the owner's first flip after WINDOW_MS counts.
//   A flip inside WINDOW_MS after such a link-up is taken for the initial state: flipping off and on again starts it.
// - Momentary buttons are left as they were: a button reported held at link-up is somebody pressing it.
class SwitchResync {
  public:
    static constexpr uint8_t COUNT = 3; // brew, steam, and the water switch of a dual-boiler controller
    // Two and a half times the slowest arrival above, and short enough that the owner rarely flips a switch inside it.
    static constexpr uint32_t WINDOW_MS = 5000;

    enum class Verdict : uint8_t {
        EDGE,     // a flip, or a momentary button: act on it as before
        FOUND_ON, // on since before the link came up: take the state, act on nothing
        IGNORE,   // still on since then: wait until it has been off
    };

    // The controller link came up. The module's first link after its own start counts too.
    void linkUp(uint32_t now) {
        upAt = now;
        for (bool &a : awaiting)
            a = true;
    }

    // One switch report from the controller. `latching`: the buttons are latching switches, not momentary buttons.
    Verdict classify(uint8_t index, bool on, bool latching, uint32_t now) {
        if (index >= COUNT)
            return Verdict::EDGE;
        const bool initial = awaiting[index] && now - upAt < WINDOW_MS;
        if (awaiting[index] && !initial)
            foundOn[index] = false;
        awaiting[index] = false;
        if (!on || !latching) {
            foundOn[index] = false;
            return Verdict::EDGE;
        }
        if (foundOn[index])
            return Verdict::IGNORE;
        if (!initial)
            return Verdict::EDGE;
        foundOn[index] = true;
        return Verdict::FOUND_ON;
    }

    // Found on at a link-up and not reported off since.
    bool isFoundOn(uint8_t index) const { return index < COUNT && foundOn[index]; }

  private:
    uint32_t upAt = 0;
    bool awaiting[COUNT] = {};
    bool foundOn[COUNT] = {};
};

#endif // SWITCH_RESYNC_H
