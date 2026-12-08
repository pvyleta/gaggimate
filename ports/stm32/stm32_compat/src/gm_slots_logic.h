#pragma once
// SQ-02 (STM32-PORT.md section 13): the pure parts of the update path through the module. Shared by the bootloader
// (src/stm32_bootloader/), the slot builds of the controller (src/controller/stm32_slots.cpp), scripts/gm_slot_header.py
// (which mirrors the layout in Python) and test/test_slots_logic. Free of device headers, Arduino and FreeRTOS.
//
// What is here: the flash layout (13.2), the slot header and the image info block (13.3), the STM32 CRC unit's CRC-32 in
// software, the header checks, and decide(), the bootloader's choice at each reset (13.4). Every layout value below is part
// of the frozen path (13.11): the bootloader is written only over the ST-Link, so a change here would leave bootloaders in
// the field reading a layout they do not know. A new layout needs a new LAYOUT value, never an edit of this one.
#include <stddef.h>
#include <stdint.h>

namespace gm_slots {

// ---- Flash layout (13.2) -------------------------------------------------------------------------------------------------
inline constexpr uint32_t BOOTLOADER_BASE = 0x08000000u;
inline constexpr uint32_t BOOTLOADER_SIZE = 0x4000u; // sector 0
inline constexpr uint8_t SLOT_COUNT = 2;
inline constexpr uint8_t SLOT_A = 0;
inline constexpr uint8_t SLOT_B = 1;
inline constexpr uint8_t NO_SLOT = 0xFF;
inline constexpr uint32_t SLOT_BASE[SLOT_COUNT] = {0x08004000u, 0x08040000u}; // sectors 1 to 5, sectors 6 and 7
inline constexpr uint32_t SLOT_SIZE[SLOT_COUNT] = {0x3C000u, 0x40000u};
inline constexpr uint8_t SLOT_FIRST_SECTOR[SLOT_COUNT] = {1, 6};
inline constexpr uint32_t HEADER_BYTES = 512; // keeps the vector table 512 B aligned, as VTOR needs for 102 entries (13.1)
inline constexpr uint32_t HEADER_WORDS = HEADER_BYTES / 4;

inline constexpr uint32_t imageRoom(uint8_t slot) { return SLOT_SIZE[slot] - HEADER_BYTES; }
inline constexpr uint32_t vectorTableAddress(uint8_t slot) { return SLOT_BASE[slot] + HEADER_BYTES; }
inline constexpr uint8_t otherSlot(uint8_t slot) { return slot == SLOT_A ? SLOT_B : SLOT_A; }

// The F411's eight flash sectors (13.1, 13.2): four of 16 KB, one of 64 KB, three of 128 KB. SECTOR_BASE[8] is the end of flash.
// Stage 2's receiver erases a sector when the first chunk for it arrives (13.6).
inline constexpr uint8_t SECTOR_COUNT = 8;
inline constexpr uint32_t SECTOR_BASE[SECTOR_COUNT + 1] = {0x08000000u, 0x08004000u, 0x08008000u, 0x0800C000u, 0x08010000u,
                                                           0x08020000u, 0x08040000u, 0x08060000u, 0x08080000u};
// The sector that holds `address`, or SECTOR_COUNT outside flash.
inline constexpr uint8_t sectorOf(uint32_t address) {
    if (address < SECTOR_BASE[0])
        return SECTOR_COUNT;
    for (uint8_t sector = 0; sector < SECTOR_COUNT; ++sector)
        if (address < SECTOR_BASE[sector + 1])
            return sector;
    return SECTOR_COUNT;
}
inline constexpr uint8_t slotLastSector(uint8_t slot) { return sectorOf(SLOT_BASE[slot] + SLOT_SIZE[slot] - 1); }
static_assert(SECTOR_BASE[SLOT_FIRST_SECTOR[SLOT_A]] == SLOT_BASE[SLOT_A] &&
                  SECTOR_BASE[SLOT_FIRST_SECTOR[SLOT_B]] == SLOT_BASE[SLOT_B],
              "a slot does not start at its first sector");
static_assert(SLOT_BASE[SLOT_A] + SLOT_SIZE[SLOT_A] == SLOT_BASE[SLOT_B] &&
                  SLOT_BASE[SLOT_B] + SLOT_SIZE[SLOT_B] == SECTOR_BASE[SECTOR_COUNT],
              "the slots do not fill sectors 1 to 7");

// The first two words of an image are its vector table's initial stack pointer and reset handler. The bootloader starts an image
// only if the stack pointer is in the F411's 128 KB of SRAM and the reset handler is Thumb code inside the image;
// scripts/gm_slot_header.py makes the same check before it writes slot.bin.
inline constexpr uint32_t SRAM_FIRST = 0x20000000u;
inline constexpr uint32_t SRAM_LIMIT = 0x20020000u;
inline constexpr bool vectorTableFits(uint8_t slot, uint32_t size, uint32_t stackPointer, uint32_t resetHandler) {
    const uint32_t start = vectorTableAddress(slot);
    const uint32_t entry = resetHandler & ~1u;
    return stackPointer > SRAM_FIRST && stackPointer <= SRAM_LIMIT && (resetHandler & 1u) != 0 && entry >= start &&
           entry < start + size;
}

// The bootloader's own constant at the end of sector 0, so that the application and the module can tell which bootloader
// they talk to (BL_INFO_* words, in this order).
inline constexpr uint32_t BL_INFO_ADDRESS = BOOTLOADER_BASE + BOOTLOADER_SIZE - 16;
inline constexpr uint32_t BL_INFO_MAGIC = 0x4C424D47u; // "GMBL"
// 1: stage 1, no receiver; 2: stage 2, receives updates over J1 (13.6); 3: refuses an update that would erase the only
// confirmed image (lastConfirmed()).
inline constexpr uint32_t BL_VERSION = 3;

// The bootloader's version from its info words, or 0 if sector 0 holds no bootloader of ours.
inline constexpr uint32_t bootloaderVersion(const uint32_t *info) {
    return info[0] == BL_INFO_MAGIC && info[2] == ~BL_INFO_MAGIC ? info[1] : 0;
}

// ---- Slot header, layout 1 (13.3) ----------------------------------------------------------------------------------------
// Word indices into the 128-word header. The fixed part (MAGIC to HEADER_CRC) is written once, at install; the flag words
// after it are each written at most once and never erased until the slot is installed again.
enum HeaderWord : uint8_t {
    H_MAGIC = 0,       // MAGIC, written last of the install
    H_LAYOUT = 1,      // LAYOUT
    H_SEQ = 2,         // install sequence number
    H_SIZE = 3,        // image size in bytes
    H_IMAGE_CRC = 4,   // crc32Image() of the image
    H_MD5 = 5,         // 4 words: the image's MD5, as BEGIN sent it
    H_SLOT = 9,        // the slot the image was linked for
    H_VERSION = 10,    // 16 words: the version string, NUL-padded (64 B)
    H_HEADER_CRC = 26, // crc32Words() of words H_LAYOUT to H_VERSION + 15
    H_CONFIRMED = 32,  // the application writes CONFIRM_VALUE (any value but ERASED counts)
    H_REJECTED = 33,   // the bootloader writes the REJECT_* reason (any value but ERASED counts)
    H_BOOTS = 34,      // MAX_BOOTS words: one per start of an unconfirmed image, the BOOT_* cause of the reset before it
    H_ACTIVATIONS = 48 // ACTIVATION_PAIRS pairs: a new sequence number and its complement (ACTIVATE, stage 2)
};

inline constexpr uint32_t MAGIC = 0x31534D47u; // "GMS1"
inline constexpr uint32_t LAYOUT = 1;
inline constexpr uint32_t ERASED = 0xFFFFFFFFu;
inline constexpr uint8_t MD5_WORDS = 4;
inline constexpr uint8_t VERSION_BYTES = 64;
inline constexpr uint32_t CONFIRM_VALUE = 0x464E4F43u; // "CONF"

inline constexpr uint8_t MAX_FAILURES = 3; // failed trials before a revert (SQ-02 Q4)
inline constexpr uint8_t MAX_BOOTS = 10;   // unconfirmed boots before a revert (SQ-02 Q4)
inline constexpr uint8_t ACTIVATION_PAIRS = 8;

enum BootCause : uint32_t {
    BOOT_CLEAN = 1,               // power-on, brown-out, pin or software reset, or the image's first start
    BOOT_FAILURE = 2,             // watchdog reset while the image ran: a failed trial (D6)
    BOOT_BOOTLOADER_WATCHDOG = 3, // watchdog reset while the bootloader ran: not the image's fault
};
enum RejectReason : uint32_t {
    REJECT_CRASHED = 1,
    REJECT_NEVER_CONFIRMED = 2,
};

static_assert(H_VERSION + VERSION_BYTES / 4 == H_HEADER_CRC, "the version field runs into the header CRC");
static_assert(H_HEADER_CRC < H_CONFIRMED, "the fixed part runs into the flag words");
static_assert(H_BOOTS + MAX_BOOTS <= H_ACTIVATIONS, "the boot words run into the activation pairs");
static_assert(H_ACTIVATIONS + 2 * ACTIVATION_PAIRS <= HEADER_WORDS, "the activation pairs run past the header");

inline constexpr bool isSet(uint32_t word) { return word != ERASED; }

// ---- Image info block (13.3) ---------------------------------------------------------------------------------------------
// A constant in every slot build, 16 B aligned, found by scanning the image. It says what the image is, so the bootloader
// and scripts/gm_slot_header.py do not have to trust anything else.
inline constexpr uint32_t IMAGE_INFO_MAGIC = 0x49494D47u; // "GMII"
inline constexpr uint8_t IMAGE_INFO_VERSION = 1;

struct ImageInfo {
    uint32_t magic;      // IMAGE_INFO_MAGIC
    uint32_t magicCheck; // ~IMAGE_INFO_MAGIC
    uint8_t infoVersion; // IMAGE_INFO_VERSION
    uint8_t slot;        // the slot the image is linked for
    uint8_t layout;      // the highest header layout the image writes (its confirm)
    uint8_t reserved0;
    uint32_t reserved1;
    char version[VERSION_BYTES]; // the build's version string, NUL-padded
};
static_assert(sizeof(ImageInfo) == 80, "ImageInfo is part of the frozen path");

// Offset of the image info block in `image` (size bytes), or -1. Only 16 B aligned offsets are looked at.
inline long findImageInfo(const uint8_t *image, size_t size) {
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

// ---- CRC-32 as the F411's CRC unit computes it --------------------------------------------------------------------------
// Polynomial 0x04C11DB7, start 0xFFFFFFFF, one 32-bit word at a time from bit 31, no reflection, no final XOR: CRC-32/MPEG-2
// over each word's bytes from the most significant. The bootloader uses the unit; this is for the tests and the checks.
inline uint32_t crc32Word(uint32_t crc, uint32_t word) {
    crc ^= word;
    for (int bit = 0; bit < 32; ++bit)
        crc = (crc & 0x80000000u) ? (crc << 1) ^ 0x04C11DB7u : crc << 1;
    return crc;
}

inline uint32_t crc32Words(const uint32_t *words, size_t count, uint32_t crc = 0xFFFFFFFFu) {
    for (size_t i = 0; i < count; ++i)
        crc = crc32Word(crc, words[i]);
    return crc;
}

// The image CRC: little-endian words over the image, the last one padded with 0xFF bytes (erased flash).
inline uint32_t crc32Image(const uint8_t *image, size_t size) {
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

inline uint32_t headerCrc(const uint32_t *header) { return crc32Words(header + H_LAYOUT, H_HEADER_CRC - H_LAYOUT); }

// ---- Building and checking a header -------------------------------------------------------------------------------------
struct HeaderFields {
    uint32_t seq;
    uint32_t size;
    uint32_t imageCrc;
    uint8_t md5[16];
    uint8_t slot;
    const char *version; // copied up to VERSION_BYTES - 1 characters
};

// A fresh header: the fixed part filled in, magic included, every flag word erased. The bootloader writes the same words in
// flash (the magic last); scripts/gm_slot_header.py builds the same bytes for slot.bin.
inline void buildHeader(uint32_t header[HEADER_WORDS], const HeaderFields &f) {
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

enum class HeaderCheck : uint8_t { Ok, NoMagic, BadLayout, BadHeaderCrc, BadSize, WrongSlot };

// Everything about the header but the image CRC, which the caller computes over flash (the bootloader with the CRC unit).
inline HeaderCheck checkHeader(const uint32_t *header, uint8_t slot) {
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

// The sequence number of the last matching activation pair, else the install number. A torn pair does not match.
inline uint32_t effectiveSeq(const uint32_t *header) {
    uint32_t seq = header[H_SEQ];
    for (uint8_t i = 0; i < ACTIVATION_PAIRS; ++i) {
        const uint32_t value = header[H_ACTIVATIONS + 2 * i];
        const uint32_t check = header[H_ACTIVATIONS + 2 * i + 1];
        if (isSet(value) && check == ~value)
            seq = value;
    }
    return seq;
}

// ---- What decide() needs to know about a slot ---------------------------------------------------------------------------
struct SlotState {
    bool valid = false; // checkHeader() is Ok and the image CRC matches
    uint32_t seq = 0;   // effectiveSeq()
    bool confirmed = false;
    bool rejected = false;
    uint8_t bootsUsed = 0; // boot words written (a torn one counts)
    uint8_t failures = 0;  // boot words holding BOOT_FAILURE
};

inline SlotState slotState(const uint32_t *header, bool valid) {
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

// ---- Mode word and reset flags (13.8) ------------------------------------------------------------------------------------
// BKP17R: the application writes MODE_ENTER_UPDATE before it resets into the bootloader (stage 2); the bootloader writes
// MODE_IN_BOOTLOADER while it runs and clears it just before it starts a slot. BKP18R and BKP19R carry RCC_CSR's reset flags
// and their complement from the bootloader to the application's post-mortem.
inline constexpr uint32_t MODE_NONE = 0;
inline constexpr uint32_t MODE_ENTER_UPDATE = 0x54445055u;  // "UPDT"
inline constexpr uint32_t MODE_IN_BOOTLOADER = 0x4E524C42u; // "BLRN"
inline constexpr uint32_t RESET_IWDG = 1u << 29;            // RCC_CSR_IWDGRSTF (checked against the device header)
inline constexpr uint32_t RESET_FLAGS = 0xFE000000u;        // RCC_CSR bits 25 to 31, as gm_postmortem_logic.h

inline BootCause resetCause(uint32_t resetFlags, uint32_t mode) {
    if ((resetFlags & RESET_IWDG) == 0)
        return BOOT_CLEAN;
    return mode == MODE_IN_BOOTLOADER ? BOOT_BOOTLOADER_WATCHDOG : BOOT_FAILURE;
}

// ---- The boot decision (13.4) --------------------------------------------------------------------------------------------
enum class Action : uint8_t { Start, Wait };

struct FlagWrite {
    uint8_t slot;
    uint8_t word;
    uint32_t value;
};

struct Decision {
    Action action = Action::Wait;
    uint8_t slot = NO_SLOT;       // the slot to start
    bool updateRequested = false; // waits because the application asked (MODE_ENTER_UPDATE)
    uint8_t writeCount = 0;       // flag words to program, in this order, before the start
    FlagWrite writes[SLOT_COUNT + 1];
};

// The valid slots that are not rejected, highest sequence number first (A first on a tie). Returns how many.
inline uint8_t candidates(const SlotState slots[SLOT_COUNT], uint8_t out[SLOT_COUNT]) {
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

// What to start at this reset, and which flag words to write first. `mode` is BKP17R as the bootloader found it and
// `resetFlags` is RCC_CSR as it found it. Pure: the bootloader applies the result.
inline Decision decide(const SlotState slots[SLOT_COUNT], uint32_t mode, uint32_t resetFlags) {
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

// The slot an update goes to (13.6): the one decide() would not start after a clean reset, or A when it would start none. The
// application's free slot is simply the other one; the two agree except when the running image is about to be rejected.
inline uint8_t freeSlotFor(const SlotState slots[SLOT_COUNT]) {
    const Decision d = decide(slots, MODE_NONE, 0);
    return d.action == Action::Start ? otherSlot(d.slot) : SLOT_A;
}

// True if `slot` holds the only image decide() can fall back to for good: valid, confirmed and not rejected, while the other
// slot holds no such image. That is the free slot while the newest image runs on trial, and an update into it would erase
// the last confirmed build before the new one has proved itself, so the receiver refuses it.
inline bool lastConfirmed(const SlotState slots[SLOT_COUNT], uint8_t slot) {
    const auto good = [slots](uint8_t s) { return slots[s].valid && slots[s].confirmed && !slots[s].rejected; };
    return good(slot) && !good(otherSlot(slot));
}

} // namespace gm_slots
