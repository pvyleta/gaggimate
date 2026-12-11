#ifndef STARTUP_MODE_HOLD_H
#define STARTUP_MODE_HOLD_H

#include <stdint.h>

#include <display/core/constants.h>

// A mode that the module chooses on its own (the startup mode, the auto-wakeup's Brew) waits until the module's start-up
// controller update check (ControllerSlots, GM_CONTROLLER_SLOTS) has decided. The check updates the controller only while the
// machine is in Standby (firmware-update.md 8.1, 8.3), and the startup mode would otherwise apply about half a second
// before the check asks INFO, so with startupMode Brew the update would wait for the standby timeout. Meanwhile the machine
// stays in Standby, the mode Controller::setup() starts in, with heater setpoint 0.
// Pure, no Arduino: test/fork/test_startup_mode_hold.
//
// - Only a mode other than Standby is held, and only while the check runs.
// - The check deciding releases it. So does LIMIT_MS after the first hold while the check has not started an install, so
//   that a stuck check never keeps the machine cold; past the limit the check waits for Standby.
// - Once the install has started (ACTIVATE or BEGIN sent), the time limit no longer releases the mode: the controller resets
//   and is written meanwhile, and switching it to Brew then would apply that mode to whichever build answers first. The
//   install always ends: a switch back waits up to 5 minutes for an application, the transfer gives up after its retries and
//   the follow-up stops 5 minutes after it, so a controller that never comes back holds Standby ~10 minutes plus the transfer.
// - Any other change of mode drops the held mode: the owner pressing Brew, Steam or Standby, a plugin, the standby timeout.
//   The one exception is the Standby that the module's disconnect path sets when the install's own reset drops the link: the
//   caller reports that link loss with linkLost() first, and the Standby after it keeps the hold.
// - The caller drops it too on a link loss outside the install, a controller error and an autotune start. Each of these
//   would leave the machine in Standby after the startup mode had been applied, so that is where it stays.
// - cancels() counts the drops and the owner's Standby, so that the caller can tell whether one came between poll() handing
//   out the mode and the switch to it.
class StartupModeHold {
  public:
    static constexpr uint32_t LIMIT_MS = 60000;
    static constexpr int NONE = -1;

    enum class Stage : uint8_t {
        Checking,   // the check runs and has sent nothing that changes the controller
        Installing, // ACTIVATE or BEGIN sent: until an application answers again
        Decided,
    };

    // The module would switch to `mode` on its own. True if the mode is held: the caller must not apply it now.
    bool request(int mode, bool checking, uint32_t now) {
        if (mode == MODE_STANDBY || mode < 0 || !checking)
            return false;
        if (pending == NONE)
            since = now; // a second request keeps the first one's time limit
        pending = mode;
        return true;
    }

    // The link dropped while the install runs: the Standby that the disconnect path sets next is not the owner's.
    void linkLost() { automaticStandby = true; }

    // Every mode change, as Controller::setMode() announces it ("controller:mode:change"), the release's own included.
    void onModeChange(int mode) {
        const bool expected = mode == MODE_STANDBY && automaticStandby;
        automaticStandby = false;
        if (expected)
            return;
        if (mode == MODE_STANDBY)
            ++cancelCount;
        pending = NONE;
    }

    // True if a mode was held.
    bool drop() {
        const bool held = pending != NONE;
        pending = NONE;
        ++cancelCount;
        return held;
    }

    // Polled. The mode to switch to now, or NONE.
    int poll(Stage stage, uint32_t now) {
        if (pending == NONE || stage == Stage::Installing || (stage == Stage::Checking && now - since < LIMIT_MS))
            return NONE;
        const int mode = pending;
        pending = NONE;
        return mode;
    }

    bool holding() const { return pending != NONE; }
    uint32_t cancels() const { return cancelCount; }

  private:
    int pending = NONE;
    uint32_t since = 0;
    bool automaticStandby = false;
    uint32_t cancelCount = 0;
};

#endif // STARTUP_MODE_HOLD_H
