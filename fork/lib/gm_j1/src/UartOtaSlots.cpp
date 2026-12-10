#include "UartOtaSlots.h"

namespace gm_uart_ota {

size_t encodeInfo(const InfoAnswer &info, uint8_t *out, size_t cap) {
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

bool decodeInfo(const uint8_t *in, size_t length, InfoAnswer &info) {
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

size_t encodeActivate(uint8_t slot, const uint8_t md5[MD5_LEN], uint8_t out[ACTIVATE_LEN]) {
    out[0] = CMD_ACTIVATE;
    out[ACTIVATE_SLOT_AT] = slot;
    for (size_t i = 0; i < MD5_LEN; ++i)
        out[ACTIVATE_MD5_AT + i] = md5[i];
    return ACTIVATE_LEN;
}

AppAction appAction(const uint8_t *request, size_t length, uint8_t out[RESPONSE_LEN]) {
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
        if (length >= ACTIVATE_LEN && request[ACTIVATE_SLOT_AT] < SLOT_COUNT)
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

Plan planUpdate(const InfoAnswer &info, const uint8_t md5ForSlot[SLOT_COUNT][MD5_LEN]) {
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

FollowUpStep followUpStep(const InfoAnswer &info, bool abortSent) {
    if (info.who != WHO_BOOTLOADER)
        return FollowUpStep::Ask;
    if (!abortSent && (startable(info.slots[0]) || startable(info.slots[1])))
        return FollowUpStep::Abort;
    return FollowUpStep::Pause;
}

uint8_t followUpSlot(const Plan &plan) { return plan.kind == PlanKind::Revert ? static_cast<uint8_t>(1 - plan.slot) : plan.slot; }

Refusal refusalOf(const uint8_t *answer, uint8_t who) {
    const uint8_t cmd = static_cast<uint8_t>(answer[0] & ~RESPONSE_FLAG);
    const uint32_t value = getU32(answer + 2);
    if (answer[1] != STATUS_BAD_STATE || (cmd != CMD_BEGIN && cmd != CMD_ACTIVATE))
        return Refusal::Other;
    if (value == wire(BusyReason::Busy) && who == WHO_APPLICATION)
        return Refusal::Busy;
    if (value == wire(ActivateReason::NoActivationLeft) && cmd == CMD_ACTIVATE)
        return Refusal::NoActivationLeft;
    return Refusal::Other;
}

uint32_t busyRetryDelayMs(uint8_t refusals) {
    if (refusals == 0 || refusals > BUSY_RETRIES)
        return 0;
    uint32_t delay = BUSY_FIRST_RETRY_MS;
    for (uint8_t i = 1; i < refusals && delay < BUSY_RETRY_CAP_MS; ++i)
        delay *= 2;
    return delay < BUSY_RETRY_CAP_MS ? delay : BUSY_RETRY_CAP_MS;
}

SpentSlot spentSlot(const InfoAnswer &info, uint8_t slot) {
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

bool stillSpent(const SpentSlot &spent, const InfoAnswer &info) {
    if (!spent.known || spent.slot >= SLOT_COUNT)
        return false;
    const SlotInfo &now = info.slots[spent.slot];
    return now.valid && now.seq == spent.seq && sameMd5(now.md5, spent.md5);
}

bool keepSpent(const SpentSlot &spent, const InfoAnswer &info, const uint8_t md5ForSlot[SLOT_COUNT][MD5_LEN]) {
    return stillSpent(spent, info) && sameMd5(spent.md5, md5ForSlot[spent.slot]);
}

ActivateStep activateStep(const InfoAnswer &info, uint8_t slot, const SpentSlot &spent) {
    if (slot >= SLOT_COUNT || spent.slot != slot || !stillSpent(spent, info))
        return ActivateStep::Activate;
    if (spent.sendFailed)
        return ActivateStep::Stop;
    if (!confirmedBuild(info.slots[1 - slot]))
        return ActivateStep::Wait;
    return ActivateStep::Send;
}

uint8_t failedTrials(const SlotInfo &slot) {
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
