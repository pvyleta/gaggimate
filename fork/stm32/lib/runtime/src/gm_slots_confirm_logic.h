#pragma once
// When a trial image of the controller may confirm itself (firmware-update.md 6), from plain values, so that
// test/fork/test_slots_confirm runs it on the host. GmControllerHooks::slotConfirmReady() reads the controller and asks it on
// every loop pass of a slot build; gm_slots_poll() adds the 60 s since boot and the header's checks.
#include <GaggiMateComm.h>
#include <stddef.h>

namespace gm_slots {

// The module pings every 2 s while the protocol versions match.
inline constexpr unsigned long PING_FRESH_MS = 5000;

// connected: the link to the module is up. error: the controller's errorState. ping: when the module last sent a message
// (handlePing()), 0 before the first; a reconnect alone does not set it. now: millis(), read before ping, so a message that
// lands in between is newer than `now` and does not count. pumpPower and valveOpen: what the pump and the brew valve were
// last told. True if the image may confirm itself: linked, a message from the module within PING_FRESH_MS, no error, pump
// and valve off.
inline bool confirmReady(bool connected, size_t error, unsigned long ping, unsigned long now, float pumpPower, bool valveOpen) {
    return connected && error == static_cast<size_t>(ERROR_CODE_NONE) && ping != 0 && ping <= now &&
           now - ping <= PING_FRESH_MS && pumpPower <= 0.0f && !valveOpen;
}

} // namespace gm_slots
