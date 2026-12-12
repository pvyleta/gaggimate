#ifndef REJECTION_NOTE_H
#define REJECTION_NOTE_H

// How the module's controller log describes a slot that the bootloader rejected: its boots and, apart from them, what failed
// (firmware-update.md 8.6). A slot rejected as never confirmed used up its boots without confirming itself, which by itself
// is no failure: the image confirms itself only after 60 s of running idle with the module's pings (firmware-update.md 6), so
// ten clean starts that each end sooner, or run without the module, reject it too. Pure; host tests in
// test/fork/test_uart_ota_slots.

#include <UartOtaSlots.h>
#include <cstddef>
#include <cstdio>

namespace gm {

// Fits every text below, with three-digit counts and reason.
constexpr size_t REJECTION_TEXT_LEN = 96;

// Writes the text that follows "slot B was " or "slot B holds this build, " into `out` (NUL-terminated, cut to `len`).
//  - crashed: its boots, and how many of them ended in a watchdog reset, the rejecting one included (failedTrials());
//  - never confirmed: its boots, and only if the boot words recorded any, the watchdog resets before the last boot. The end
//    of the last run is recorded nowhere: a watchdog reset there that did not make the third failure rejects the image as
//    never confirmed and leaves no boot word;
//  - any other reason (a torn or unknown word): the reason's number, the boots and the boot words' failures.
inline void rejectionText(const gm_uart_ota::SlotInfo &slot, char *out, size_t len) {
    if (out == nullptr || len == 0)
        return;
    const unsigned boots = slot.bootsUsed;
    switch (slot.rejectReason) {
    case gm_uart_ota::REJECTED_CRASHED:
        snprintf(out, len, "rejected for crashing: %u boots, %u ended in a watchdog reset", boots,
                 static_cast<unsigned>(gm_uart_ota::failedTrials(slot)));
        return;
    case gm_uart_ota::REJECTED_NEVER_CONFIRMED:
        if (slot.failures == 0)
            snprintf(out, len, "rejected, not confirmed in %u boots", boots);
        else
            snprintf(out, len, "rejected, not confirmed in %u boots (%u watchdog reset%s before the last)", boots,
                     static_cast<unsigned>(slot.failures), slot.failures == 1 ? "" : "s");
        return;
    default:
        snprintf(out, len, "rejected (reason %u): %u boots, %u ended in a watchdog reset",
                 static_cast<unsigned>(slot.rejectReason), boots, static_cast<unsigned>(gm_uart_ota::failedTrials(slot)));
        return;
    }
}

} // namespace gm

#endif // REJECTION_NOTE_H
