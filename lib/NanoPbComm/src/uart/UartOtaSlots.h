#ifndef NANOPBCOMM_UART_OTA_SLOTS_H
#define NANOPBCOMM_UART_OTA_SLOTS_H

#include "UartOta.h"

// The two requests the fork adds to the UART update protocol in UartOta.h, for a controller with a bootloader and two flash
// slots (the BlackPill's slot builds, GM_STM32_SLOTS), and the module's choices at start and in the follow-up
// (GM_CONTROLLER_SLOTS); docs/fork/STM32-PORT.md 13.6 and 13.9 (SQ-02). Shared by three programs that are updated separately:
// the bootloader (src/stm32_bootloader/), the slot builds' receiver (UartOtaReceiverStm32.cpp) and the module
// (src/display/core/). So everything here is part of the frozen path (13.11): the command codes, the request and answer layouts
// and the reason values never change. A new field is appended under a new INFO_LAYOUT. Pure, no Arduino: test_uart_ota_slots.
//
//   INFO      [0x05]                    -> [0x85][OK][INFO_LAYOUT u32] then the InfoAnswer fields below (INFO_RESPONSE_LEN)
//   ACTIVATE  [0x06][slot u8][md5 x16]  -> make that slot, which already holds an image with this MD5, the one that starts
//
// Both ends answer INFO. The application answers BEGIN and ACTIVATE by resetting into the bootloader without an answer, so
// the sender's retransmit reaches the bootloader, which answers it.
namespace gm_uart_ota {

enum SlotCommand : uint8_t {
    CMD_INFO = 0x05,
    CMD_ACTIVATE = 0x06,
};

constexpr size_t ACTIVATE_LEN = 1 + 1 + MD5_LEN;
constexpr uint32_t INFO_LAYOUT = 1;

constexpr uint8_t WHO_APPLICATION = 0;
constexpr uint8_t WHO_BOOTLOADER = 1;
constexpr uint8_t SLOT_NONE = 0xFF;
constexpr uint8_t SLOT_COUNT = 2;
constexpr size_t VERSION_LEN = 64; // the slot header's version field, NUL-padded

// The value of an answer that is not OK, by status. The bootloader and the application answer with these; the module logs them.
enum Reason : uint32_t {
    // BAD_STATE from the application to BEGIN or ACTIVATE
    REASON_BUSY = 1, // pump, valve or heater on, or autotune running: the machine is not idle
    // BEGIN_FAILED from the bootloader
    REASON_SIZE = 1,           // size 0, or more than the free slot holds
    REASON_LAST_CONFIRMED = 2, // the free slot holds the only confirmed image (bootloader v3 on)
    // WRITE_FAILED from the bootloader to DATA
    REASON_NOT_FOR_SLOT = 1, // the first chunk's vector table is not a program for the free slot
    REASON_ERASE = 2,
    REASON_PROGRAM = 3,
    REASON_ALIGNMENT = 4, // a chunk that is not a whole number of words and not the last one
    // VERIFY_FAILED from the bootloader to END
    REASON_MD5 = 1,
    REASON_NO_IMAGE_INFO = 2,
    REASON_WRONG_SLOT = 3,
    REASON_NEWER_LAYOUT = 4,
    REASON_VECTOR_TABLE = 5,
    REASON_HEADER_WRITE = 6,
    // BAD_STATE from the bootloader to ACTIVATE
    REASON_TRANSFER_RUNNING = 1,
    REASON_NOT_VALID = 2,
    REASON_NOT_CONFIRMED = 3,
    REASON_REJECTED = 4,
    REASON_OTHER_MD5 = 5,
    REASON_NO_ACTIVATION_LEFT = 6,
    REASON_ACTIVATION_WRITE = 7,
};

struct SlotInfo {
    bool valid = false; // header and image check out (the bootloader would start it)
    bool confirmed = false;
    bool rejected = false;
    uint8_t rejectReason = 0; // the header's rejected word, 0 if not rejected (REJECTED_CRASHED, REJECTED_NEVER_CONFIRMED)
    uint8_t bootsUsed = 0;    // boot words written while on trial
    uint8_t failures = 0;     // of those, failed trials
    uint32_t seq = 0;
    uint32_t size = 0;
    uint8_t md5[MD5_LEN] = {};
    char version[VERSION_LEN + 1] = {}; // always NUL-terminated
};

struct InfoAnswer {
    uint8_t who = WHO_APPLICATION;
    uint8_t running = SLOT_NONE; // the slot the application runs from; SLOT_NONE from the bootloader
    uint8_t free = 0;            // the slot an update goes to
    uint32_t bootloaderVersion = 0;
    SlotInfo slots[SLOT_COUNT];
};

// Wire layout, after the 6 B response: who, running, free, reserved, bootloader version (u32), then per slot: flags
// (bit 0 valid, 1 confirmed, 2 rejected), reject reason, boots used, failures, seq (u32), size (u32), md5, version (64 B).
constexpr size_t INFO_FIXED_LEN = RESPONSE_LEN + 4 + 4;
constexpr size_t SLOT_INFO_LEN = 4 + 4 + 4 + MD5_LEN + VERSION_LEN;
constexpr size_t INFO_RESPONSE_LEN = INFO_FIXED_LEN + SLOT_COUNT * SLOT_INFO_LEN;
static_assert(INFO_RESPONSE_LEN == 198, "the INFO answer is part of the frozen path");

constexpr uint8_t SLOT_FLAG_VALID = 0x01;
constexpr uint8_t SLOT_FLAG_CONFIRMED = 0x02;
constexpr uint8_t SLOT_FLAG_REJECTED = 0x04;

inline void putResponse(uint8_t *out, uint8_t cmd, uint8_t status, uint32_t value) {
    out[0] = cmd | RESPONSE_FLAG;
    out[1] = status;
    putU32(out + 2, value);
}

// Writes the whole INFO answer; returns INFO_RESPONSE_LEN, or 0 if `cap` is too small.
inline size_t encodeInfo(const InfoAnswer &info, uint8_t *out, size_t cap) {
    if (out == nullptr || cap < INFO_RESPONSE_LEN)
        return 0;
    putResponse(out, CMD_INFO, STATUS_OK, INFO_LAYOUT);
    uint8_t *p = out + RESPONSE_LEN;
    p[0] = info.who;
    p[1] = info.running;
    p[2] = info.free;
    p[3] = 0;
    putU32(p + 4, info.bootloaderVersion);
    p += 8;
    for (uint8_t slot = 0; slot < SLOT_COUNT; ++slot) {
        const SlotInfo &s = info.slots[slot];
        p[0] = static_cast<uint8_t>((s.valid ? SLOT_FLAG_VALID : 0) | (s.confirmed ? SLOT_FLAG_CONFIRMED : 0) |
                                    (s.rejected ? SLOT_FLAG_REJECTED : 0));
        p[1] = s.rejectReason;
        p[2] = s.bootsUsed;
        p[3] = s.failures;
        putU32(p + 4, s.seq);
        putU32(p + 8, s.size);
        for (size_t i = 0; i < MD5_LEN; ++i)
            p[12 + i] = s.md5[i];
        bool ended = false; // NUL-padded: nothing after the first NUL
        for (size_t i = 0; i < VERSION_LEN; ++i) {
            ended = ended || s.version[i] == '\0';
            p[12 + MD5_LEN + i] = ended ? 0 : static_cast<uint8_t>(s.version[i]);
        }
        p += SLOT_INFO_LEN;
    }
    return INFO_RESPONSE_LEN;
}

// Reads an INFO answer. False unless it is a whole answer of layout 1 or later (later layouts only append).
inline bool decodeInfo(const uint8_t *in, size_t length, InfoAnswer &info) {
    if (in == nullptr || length < INFO_RESPONSE_LEN || in[0] != (CMD_INFO | RESPONSE_FLAG) || in[1] != STATUS_OK ||
        getU32(in + 2) < INFO_LAYOUT)
        return false;
    const uint8_t *p = in + RESPONSE_LEN;
    info.who = p[0];
    info.running = p[1];
    info.free = p[2];
    info.bootloaderVersion = getU32(p + 4);
    p += 8;
    for (uint8_t slot = 0; slot < SLOT_COUNT; ++slot) {
        SlotInfo &s = info.slots[slot];
        s.valid = (p[0] & SLOT_FLAG_VALID) != 0;
        s.confirmed = (p[0] & SLOT_FLAG_CONFIRMED) != 0;
        s.rejected = (p[0] & SLOT_FLAG_REJECTED) != 0;
        s.rejectReason = p[1];
        s.bootsUsed = p[2];
        s.failures = p[3];
        s.seq = getU32(p + 4);
        s.size = getU32(p + 8);
        for (size_t i = 0; i < MD5_LEN; ++i)
            s.md5[i] = p[12 + i];
        for (size_t i = 0; i < VERSION_LEN; ++i)
            s.version[i] = static_cast<char>(p[12 + MD5_LEN + i]);
        s.version[VERSION_LEN] = '\0';
        p += SLOT_INFO_LEN;
    }
    return info.free < SLOT_COUNT && (info.running < SLOT_COUNT || info.running == SLOT_NONE) &&
           (info.who == WHO_APPLICATION || info.who == WHO_BOOTLOADER);
}

inline size_t encodeActivate(uint8_t slot, const uint8_t md5[MD5_LEN], uint8_t out[ACTIVATE_LEN]) {
    out[0] = CMD_ACTIVATE;
    out[1] = slot;
    for (size_t i = 0; i < MD5_LEN; ++i)
        out[2 + i] = md5[i];
    return ACTIVATE_LEN;
}

inline bool sameMd5(const uint8_t a[MD5_LEN], const uint8_t b[MD5_LEN]) {
    for (size_t i = 0; i < MD5_LEN; ++i)
        if (a[i] != b[i])
            return false;
    return true;
}

// ---- The application's side (slot builds) --------------------------------------------------------------------------------
// What the running application does with a request on the OTA channel. It never erases or writes flash: everything that would
// is the bootloader's (D2).
enum class AppAction : uint8_t {
    Ignore,          // no answer (an unknown command, as the refusal did)
    Answer,          // send the answer written to `out`
    Info,            // answer INFO from the two slot headers
    EnterBootloader, // BEGIN or ACTIVATE: if the machine is idle, outputs off and reset into the bootloader with no answer;
                     // if not, answer BAD_STATE with REASON_BUSY (busyAnswer())
};

inline AppAction appAction(const uint8_t *request, size_t length, uint8_t out[RESPONSE_LEN]) {
    if (request == nullptr || length == 0 || length > DATA_HEADER_LEN + CHUNK_SIZE)
        return AppAction::Ignore;
    switch (request[0]) {
    case CMD_INFO:
        return AppAction::Info;
    case CMD_BEGIN:
        if (length >= BEGIN_LEN)
            return AppAction::EnterBootloader;
        putResponse(out, CMD_BEGIN, STATUS_MALFORMED, 0);
        return AppAction::Answer;
    case CMD_ACTIVATE:
        if (length >= ACTIVATE_LEN && request[1] < SLOT_COUNT)
            return AppAction::EnterBootloader;
        putResponse(out, CMD_ACTIVATE, STATUS_MALFORMED, 0);
        return AppAction::Answer;
    case CMD_DATA:
    case CMD_END:
        putResponse(out, request[0], STATUS_BAD_STATE, 0); // no transfer runs in the application
        return AppAction::Answer;
    case CMD_ABORT:
        putResponse(out, CMD_ABORT, STATUS_OK, 0);
        return AppAction::Answer;
    default:
        return AppAction::Ignore;
    }
}

inline void busyAnswer(uint8_t cmd, uint8_t out[RESPONSE_LEN]) { putResponse(out, cmd, STATUS_BAD_STATE, REASON_BUSY); }

// ---- The module's choice at start (13.9) ----------------------------------------------------------------------------------
enum class PlanKind : uint8_t {
    UpToDate, // the slot that runs (or that the bootloader will start) holds the module's build for it
    Rejected, // the free slot holds the module's build, rejected: never sent again on its own (D7)
    Activate, // the free slot holds the module's build, confirmed: switch to it with no transfer (D8)
    Revert,   // the free slot holds another build, the only confirmed one, and the current build is on trial: switch back to
              // the free slot first with ACTIVATE (no transfer), then plan again. Sending would erase the last confirmed build
              // before the new one had proved itself, and a bootloader before v3 does not refuse that.
    Send,     // send the module's build for the free slot
};

// Valid, confirmed and not rejected: a build the bootloader can always fall back to.
inline bool confirmedBuild(const SlotInfo &slot) { return slot.valid && slot.confirmed && !slot.rejected; }

struct Plan {
    PlanKind kind = PlanKind::Send;
    uint8_t slot = 0; // the free slot (Rejected, Activate, Revert, Send) or the current one (UpToDate)
};

// `md5ForSlot[s]` is the MD5 of the module's build linked for slot s.
inline Plan planUpdate(const InfoAnswer &info, const uint8_t md5ForSlot[SLOT_COUNT][MD5_LEN]) {
    Plan plan;
    const uint8_t freeSlot = info.free < SLOT_COUNT ? info.free : 0;
    const uint8_t current = static_cast<uint8_t>(1 - freeSlot); // the running slot, or the one the bootloader starts
    const SlotInfo &now = info.slots[current];
    if (now.valid && !now.rejected && sameMd5(now.md5, md5ForSlot[current]) &&
        (info.who == WHO_BOOTLOADER || info.running == current)) {
        plan.kind = PlanKind::UpToDate;
        plan.slot = current;
        return plan;
    }
    plan.slot = freeSlot;
    const SlotInfo &target = info.slots[freeSlot];
    if (target.valid && sameMd5(target.md5, md5ForSlot[freeSlot])) {
        if (target.rejected) {
            plan.kind = PlanKind::Rejected;
            return plan;
        }
        if (target.confirmed) {
            plan.kind = PlanKind::Activate;
            return plan;
        }
    }
    plan.kind = confirmedBuild(target) && !confirmedBuild(now) ? PlanKind::Revert : PlanKind::Send;
    return plan;
}

// ---- The module's follow-up after an install (13.9 step 6, T-37) ---------------------------------------------------------
// The bootloader restarts its 30 s give-up at every request on the OTA channel, INFO included (src/stm32_bootloader/
// boot_update.cpp), and it is updated only over the ST-Link (13.11), so the module has to stop holding it there itself. A
// follow-up that kept asking INFO would keep a bootloader that waits after a failure (a refused ACTIVATE, no answer to BEGIN)
// in its update mode for the follow-up's 5 minutes, with the machine stopped.
enum class FollowUpStep : uint8_t {
    Ask,   // an application answered: ask again at the follow-up's pace
    Abort, // the bootloader waits although it holds a slot it can start: ABORT makes it leave and start that slot at once
    Pause, // the bootloader waits with no slot to start, or still waits after the ABORT: ask nothing for longer than its give-up,
           // so that INFO never keeps it in update mode
};

// A slot the bootloader may start after a reset: one of gm_slots::candidates() (valid, not rejected). decide() can still reject
// a trial that has used its boots at that reset; then the ABORT costs one more reset into the same wait, and the next answer
// shows the rejection.
inline bool startable(const SlotInfo &slot) { return slot.valid && !slot.rejected; }

// What the follow-up does with one INFO answer. Only for the follow-up, which runs after the module's own install step has
// ended, so no transfer of the module's runs that an ABORT would cut. Not for the check at start: there a waiting bootloader is
// what lets the module send at once, also when it has no valid slot (13.17). An ABORT never undoes an install or an
// activation (the bootloader leaves after those anyway) and erases nothing; it only ends the wait that the 30 s give-up would
// end later. At most one per follow-up: a bootloader that answered it has reset, so one that still waits has nothing to start.
inline FollowUpStep followUpStep(const InfoAnswer &info, bool abortSent) {
    if (info.who != WHO_BOOTLOADER)
        return FollowUpStep::Ask;
    if (!abortSent && (startable(info.slots[0]) || startable(info.slots[1])))
        return FollowUpStep::Abort;
    return FollowUpStep::Pause;
}

// The slot the follow-up watches once the module's step for `plan` has ended, also after a failure: the slot that step wrote
// or activated. A switch back (PlanKind::Revert) that did not end with the confirmed build running leaves the trial's slot,
// the other one, in charge (T-79). A refused ACTIVATE leaves the bootloader waiting, with the machine stopped, until its 30 s
// give-up, and the module's next start would ask the same again; the follow-up's ABORT starts the trial at once instead.
inline uint8_t followUpSlot(const Plan &plan) {
    return plan.kind == PlanKind::Revert ? static_cast<uint8_t>(1 - plan.slot) : plan.slot;
}

// ---- The module's answer to a refused request (T-76) ----------------------------------------------------------------------
// Two refusals need a reaction of their own. A busy application may be idle seconds later, so the module asks again. A slot
// whose activations are used up refuses every later ACTIVATE: asking again at every start would reset the controller into its
// bootloader and back each time, so the module sends the build into that slot once instead (activateStep()).
enum class Refusal : uint8_t {
    Other,            // logged; the follow-up shows what runs
    Busy,             // the application is not idle (REASON_BUSY): ask again after busyRetryDelayMs()
    NoActivationLeft, // ACTIVATE: the slot's activation pairs are used up (activateStep())
};

// `answer` is the answer to BEGIN or ACTIVATE, at least RESPONSE_LEN bytes; `who` answered the INFO just before. REASON_BUSY
// comes only from the application. The bootloader's REASON_TRANSFER_RUNNING to ACTIVATE has the same value, and it answers
// so only when it was already waiting with a transfer of its own: never when the request reached it through the
// application's reset, which starts a bootloader with no transfer.
inline Refusal refusalOf(const uint8_t *answer, uint8_t who) {
    const uint8_t cmd = static_cast<uint8_t>(answer[0] & ~RESPONSE_FLAG);
    const uint32_t value = getU32(answer + 2);
    if (answer[1] != STATUS_BAD_STATE || (cmd != CMD_BEGIN && cmd != CMD_ACTIVATE))
        return Refusal::Other;
    if (value == REASON_BUSY && who == WHO_APPLICATION)
        return Refusal::Busy;
    if (value == REASON_NO_ACTIVATION_LEFT && cmd == CMD_ACTIVATE)
        return Refusal::NoActivationLeft;
    return Refusal::Other;
}

// After a busy refusal. The module waits for Standby before it asks, but with a protocol mismatch it cannot see the machine
// and sends it nothing, so the controller keeps the old module's last setpoint until its link-loss stop, about 21 s after
// the last ping or after the new module's link came up (PING_TIMEOUT_SECONDS in GaggiMateController.h). From then on it is
// idle. The module asks again 5, 10, 20, 30, 30 and 30 s after each refusal, about two minutes in all, which covers the stop
// even on the HSI fallback's slow clock (13.1), and then gives up until its next start. Each try plans again
// and waits for Standby first wherever the module can see the machine, so no try reaches a process that runs.
constexpr uint8_t BUSY_RETRIES = 6;
constexpr uint32_t BUSY_FIRST_RETRY_MS = 5000;
constexpr uint32_t BUSY_RETRY_CAP_MS = 30000;

// The wait after the `refusals`-th busy refusal in a row (from 1) before the next try; 0: no more tries at this start.
inline uint32_t busyRetryDelayMs(uint8_t refusals) {
    if (refusals == 0 || refusals > BUSY_RETRIES)
        return 0;
    uint32_t delay = BUSY_FIRST_RETRY_MS;
    for (uint8_t i = 1; i < refusals && delay < BUSY_RETRY_CAP_MS; ++i)
        delay *= 2;
    return delay < BUSY_RETRY_CAP_MS ? delay : BUSY_RETRY_CAP_MS;
}

// A slot whose activations are used up: the free slot of a PlanKind::Activate whose ACTIVATE the bootloader refused with
// REASON_NO_ACTIVATION_LEFT. The bootloader writes one pair per activation and erases them only when the slot is written
// again (gm_boot_receiver_logic.h), so they never come back on their own. The module keeps this in its preferences, so that
// a later start does not ask again for what is refused. It holds for as long as INFO reports the same slot valid with the
// same sequence number and MD5: an install gives a slot a new, higher sequence number, and no activation can change it.
struct SpentSlot {
    bool known = false;
    uint8_t slot = SLOT_NONE;
    uint32_t seq = 0;
    uint8_t md5[MD5_LEN] = {};
    bool sendFailed = false; // the transfer that was to renew the pairs failed
};

inline SpentSlot spentSlot(const InfoAnswer &info, uint8_t slot) {
    SpentSlot spent;
    if (slot >= SLOT_COUNT)
        return spent;
    spent.known = true;
    spent.slot = slot;
    spent.seq = info.slots[slot].seq;
    for (size_t i = 0; i < MD5_LEN; ++i)
        spent.md5[i] = info.slots[slot].md5[i];
    return spent;
}

// True while `info` shows the slot exactly as it was when its ACTIVATE was refused.
inline bool stillSpent(const SpentSlot &spent, const InfoAnswer &info) {
    if (!spent.known || spent.slot >= SLOT_COUNT)
        return false;
    const SlotInfo &now = info.slots[spent.slot];
    return now.valid && now.seq == spent.seq && sameMd5(now.md5, spent.md5);
}

// Whether the module keeps the record: while the slot is unchanged and the module still carries that build for it
// (`md5ForSlot` as for planUpdate()). A module with another build forgets it, so that coming back to this build later tries
// the transfer once more.
inline bool keepSpent(const SpentSlot &spent, const InfoAnswer &info, const uint8_t md5ForSlot[SLOT_COUNT][MD5_LEN]) {
    return stillSpent(spent, info) && sameMd5(spent.md5, md5ForSlot[spent.slot]);
}

enum class ActivateStep : uint8_t {
    Activate, // nothing known against it: ACTIVATE, as planned
    Send,     // its activations are used up: send the module's build into the slot instead, once. A full transfer writes the
              // slot again with a new header, which renews them
    Wait,     // used up, and the other slot runs a trial: sending would erase the only confirmed build, which bootloader v3
              // refuses and v2 allows. Nothing at this start; once the trial has confirmed itself, a later start sends
    Stop,     // used up, and the transfer that was to renew them failed with the slot left as it was: nothing more while that
              // lasts, so that no start repeats the same refusals. Another controller build on the module, or a slot written
              // meanwhile, ends it
};

// For PlanKind::Activate, whose `slot` is the free slot and holds the module's build, confirmed.
inline ActivateStep activateStep(const InfoAnswer &info, uint8_t slot, const SpentSlot &spent) {
    if (slot >= SLOT_COUNT || spent.slot != slot || !stillSpent(spent, info))
        return ActivateStep::Activate;
    if (spent.sendFailed)
        return ActivateStep::Stop;
    if (!confirmedBuild(info.slots[1 - slot]))
        return ActivateStep::Wait;
    return ActivateStep::Send;
}

// SlotInfo::rejectReason, the values of gm_slots::RejectReason (ports/stm32/stm32_compat/src/gm_slots_logic.h).
constexpr uint8_t REJECTED_CRASHED = 1;
constexpr uint8_t REJECTED_NEVER_CONFIRMED = 2;

// The failed trials of a rejected slot, for the module's note. The bootloader writes the crash that rejects an image as the
// rejected word, not as a boot word (gm_slots::decide()), so `failures` misses that last crash. An image that never confirmed
// itself failed every boot it had.
inline uint8_t failedTrials(const SlotInfo &slot) {
    switch (slot.rejectReason) {
    case REJECTED_CRASHED:
        return static_cast<uint8_t>(slot.failures + 1);
    case REJECTED_NEVER_CONFIRMED:
        return slot.bootsUsed;
    default:
        return slot.failures;
    }
}

} // namespace gm_uart_ota

#endif // NANOPBCOMM_UART_OTA_SLOTS_H
