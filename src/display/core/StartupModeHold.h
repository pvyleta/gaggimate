#ifndef STARTUP_MODE_HOLD_H
#define STARTUP_MODE_HOLD_H

#include <stdint.h>

#include "constants.h"

// T-35 (STM32-PORT.md 13.9): the module's start-up update check (ControllerSlots, GM_CONTROLLER_SLOTS) updates the controller
// only while the machine is in Standby (D1). Before T-35 the module switched to its startup mode about half a second before
// the check asked INFO, so with startupMode Brew the update waited for the standby timeout. Now a mode that the module chooses
// on its own (the startup mode, the auto-wakeup's Brew) waits until the check has decided. Meanwhile the machine stays in
// Standby, the mode Controller::setup() starts in, with heater setpoint 0. Pure, no Arduino: test/test_startup_mode_hold.
//
// - Only a mode other than Standby is held, and only while the check runs.
// - The check deciding releases it. So does LIMIT_MS after the first hold, so that a stuck check never keeps the machine
//   cold; past the limit the check waits for Standby, as before T-35.
// - Any other change to a mode other than Standby (the owner pressing Brew, a plugin) drops the held mode: that choice wins.
// - The caller drops it too on a link loss that the update did not cause, a controller error and an autotune start. Before
//   T-35 each of these left the machine in Standby after the startup mode, so that is where it stays.
class StartupModeHold {
  public:
    static constexpr uint32_t LIMIT_MS = 60000;
    static constexpr int NONE = -1;

    // The module would switch to `mode` on its own. True if the mode is held: the caller must not apply it now.
    bool request(int mode, bool checking, uint32_t now) {
        if (mode == MODE_STANDBY || mode < 0 || !checking)
            return false;
        if (pending == NONE)
            since = now; // a second request keeps the first one's time limit
        pending = mode;
        return true;
    }

    // Every mode change, as Controller::setMode() announces it ("controller:mode:change"), the release's own included.
    void onModeChange(int mode) {
        if (mode != MODE_STANDBY)
            pending = NONE;
    }

    // True if a mode was held.
    bool drop() {
        const bool held = pending != NONE;
        pending = NONE;
        return held;
    }

    // Polled. The mode to switch to now, or NONE.
    int poll(bool checking, uint32_t now) {
        if (pending == NONE || (checking && now - since < LIMIT_MS))
            return NONE;
        const int mode = pending;
        pending = NONE;
        return mode;
    }

    bool holding() const { return pending != NONE; }

  private:
    int pending = NONE;
    uint32_t since = 0;
};

#endif // STARTUP_MODE_HOLD_H
