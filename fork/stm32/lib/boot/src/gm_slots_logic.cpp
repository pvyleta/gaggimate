// The out-of-line parts of gm_slots_logic.h: the CRC in software, the header checks and decide(). Pure, like the header: the
// bootloader, the slot builds and test/fork/test_slots_logic compile the same code.
#include "gm_slots_logic.h"

namespace gm_slots {

long findImageInfo(const uint8_t *image, size_t size) {
    for (size_t offset = 0; offset + sizeof(ImageInfo) <= size; offset += 16) {
        const uint8_t *p = image + offset;
        const uint32_t magic = static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 |
                               static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24;
        const uint32_t check = static_cast<uint32_t>(p[4]) | static_cast<uint32_t>(p[5]) << 8 |
                               static_cast<uint32_t>(p[6]) << 16 | static_cast<uint32_t>(p[7]) << 24;
        if (magic == IMAGE_INFO_MAGIC && check == ~IMAGE_INFO_MAGIC)
            return static_cast<long>(offset);
    }
    return -1;
}

uint32_t crc32Word(uint32_t crc, uint32_t word) {
    crc ^= word;
    for (int bit = 0; bit < 32; ++bit)
        crc = (crc & 0x80000000u) ? (crc << 1) ^ 0x04C11DB7u : crc << 1;
    return crc;
}

uint32_t crc32Words(const uint32_t *words, size_t count, uint32_t crc) {
    for (size_t i = 0; i < count; ++i)
        crc = crc32Word(crc, words[i]);
    return crc;
}

uint32_t crc32Image(const uint8_t *image, size_t size) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t offset = 0; offset < size; offset += 4) {
        uint32_t word = 0;
        for (size_t i = 0; i < 4; ++i) {
            const uint8_t byte = offset + i < size ? image[offset + i] : 0xFF;
            word |= static_cast<uint32_t>(byte) << (8 * i);
        }
        crc = crc32Word(crc, word);
    }
    return crc;
}

void buildHeader(uint32_t header[HEADER_WORDS], const HeaderFields &f) {
    for (uint32_t i = 0; i < HEADER_WORDS; ++i)
        header[i] = ERASED;
    header[H_LAYOUT] = LAYOUT;
    header[H_SEQ] = f.seq;
    header[H_SIZE] = f.size;
    header[H_IMAGE_CRC] = f.imageCrc;
    for (uint8_t i = 0; i < MD5_WORDS; ++i)
        header[H_MD5 + i] = static_cast<uint32_t>(f.md5[4 * i]) | static_cast<uint32_t>(f.md5[4 * i + 1]) << 8 |
                            static_cast<uint32_t>(f.md5[4 * i + 2]) << 16 | static_cast<uint32_t>(f.md5[4 * i + 3]) << 24;
    header[H_SLOT] = f.slot;
    uint8_t text[VERSION_BYTES] = {};
    for (uint8_t i = 0; f.version != nullptr && i < VERSION_BYTES - 1 && f.version[i] != '\0'; ++i)
        text[i] = static_cast<uint8_t>(f.version[i]);
    for (uint8_t i = 0; i < VERSION_BYTES / 4; ++i)
        header[H_VERSION + i] = static_cast<uint32_t>(text[4 * i]) | static_cast<uint32_t>(text[4 * i + 1]) << 8 |
                                static_cast<uint32_t>(text[4 * i + 2]) << 16 | static_cast<uint32_t>(text[4 * i + 3]) << 24;
    header[H_HEADER_CRC] = headerCrc(header);
    header[H_MAGIC] = MAGIC;
}

HeaderCheck checkHeader(const uint32_t *header, uint8_t slot) {
    if (header[H_MAGIC] != MAGIC)
        return HeaderCheck::NoMagic;
    if (header[H_LAYOUT] != LAYOUT)
        return HeaderCheck::BadLayout;
    if (header[H_HEADER_CRC] != headerCrc(header))
        return HeaderCheck::BadHeaderCrc;
    if (header[H_SIZE] == 0 || header[H_SIZE] > imageRoom(slot))
        return HeaderCheck::BadSize;
    if (header[H_SLOT] != slot)
        return HeaderCheck::WrongSlot;
    return HeaderCheck::Ok;
}

uint32_t effectiveSeq(const uint32_t *header) {
    uint32_t seq = header[H_SEQ];
    for (uint8_t i = 0; i < ACTIVATION_PAIRS; ++i) {
        const uint32_t value = header[H_ACTIVATIONS + 2 * i];
        const uint32_t check = header[H_ACTIVATIONS + 2 * i + 1];
        if (isSet(value) && check == ~value)
            seq = value;
    }
    return seq;
}

SlotState slotState(const uint32_t *header, bool valid) {
    SlotState s;
    s.valid = valid;
    if (!valid)
        return s;
    s.seq = effectiveSeq(header);
    s.confirmed = isSet(header[H_CONFIRMED]);
    s.rejected = isSet(header[H_REJECTED]);
    for (uint8_t i = 0; i < MAX_BOOTS; ++i) {
        const uint32_t word = header[H_BOOTS + i];
        if (!isSet(word))
            break; // written in order: the first erased word ends them
        ++s.bootsUsed;
        if (word == BOOT_FAILURE)
            ++s.failures;
    }
    return s;
}

BootCause resetCause(uint32_t resetFlags, uint32_t mode) {
    if ((resetFlags & RESET_IWDG) == 0)
        return BOOT_CLEAN;
    return mode == MODE_IN_BOOTLOADER ? BOOT_BOOTLOADER_WATCHDOG : BOOT_FAILURE;
}

uint8_t candidates(const SlotState slots[SLOT_COUNT], uint8_t out[SLOT_COUNT]) {
    uint8_t count = 0;
    for (uint8_t slot = 0; slot < SLOT_COUNT; ++slot)
        if (slots[slot].valid && !slots[slot].rejected)
            out[count++] = slot;
    if (count == 2 && slots[out[1]].seq > slots[out[0]].seq) {
        const uint8_t first = out[1];
        out[1] = out[0];
        out[0] = first;
    }
    return count;
}

Decision decide(const SlotState slots[SLOT_COUNT], uint32_t mode, uint32_t resetFlags) {
    Decision d;
    if (mode == MODE_ENTER_UPDATE) {
        d.updateRequested = true;
        return d;
    }
    uint8_t order[SLOT_COUNT];
    const uint8_t count = candidates(slots, order);
    BootCause cause = resetCause(resetFlags, mode);
    for (uint8_t i = 0; i < count; ++i) {
        const uint8_t slot = order[i];
        const SlotState &s = slots[slot];
        if (s.confirmed) {
            d.action = Action::Start;
            d.slot = slot;
            return d;
        }
        // On trial. A watchdog reset is this image's failure only if it ran before (bootsUsed > 0): its first start follows
        // the bootloader's own reset after the install, or the failure of another slot.
        if (s.bootsUsed == 0 && cause == BOOT_FAILURE)
            cause = BOOT_CLEAN;
        const uint8_t failures = s.failures + (cause == BOOT_FAILURE ? 1 : 0);
        if (failures >= MAX_FAILURES) {
            d.writes[d.writeCount++] = {slot, H_REJECTED, REJECT_CRASHED};
            cause = BOOT_CLEAN; // the next candidate was not running
            continue;
        }
        if (s.bootsUsed >= MAX_BOOTS) {
            d.writes[d.writeCount++] = {slot, H_REJECTED, REJECT_NEVER_CONFIRMED};
            cause = BOOT_CLEAN;
            continue;
        }
        d.writes[d.writeCount++] = {slot, static_cast<uint8_t>(H_BOOTS + s.bootsUsed), cause};
        d.action = Action::Start;
        d.slot = slot;
        return d;
    }
    return d; // no candidate: wait for the module, with no time limit
}

uint8_t freeSlotFor(const SlotState slots[SLOT_COUNT]) {
    const Decision d = decide(slots, MODE_NONE, 0);
    return d.action == Action::Start ? otherSlot(d.slot) : SLOT_A;
}

bool lastConfirmed(const SlotState slots[SLOT_COUNT], uint8_t slot) {
    const auto good = [slots](uint8_t s) { return slots[s].valid && slots[s].confirmed && !slots[s].rejected; };
    return good(slot) && !good(otherSlot(slot));
}

} // namespace gm_slots
