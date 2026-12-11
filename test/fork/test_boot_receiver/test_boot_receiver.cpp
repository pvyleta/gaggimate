// The bootloader's receive state machine (fork/stm32/lib/boot/src/gm_boot_receiver_logic.h) against a fake of the F411's
// flash, with the sector layout and its rule that programming can only clear bits. Pins the behaviour that
// firmware-update.md 7.5 and 11.6 describe: duplicate BEGIN, resume, erase points, repeated chunk, the refusal at
// offset 0, the checks at END, INFO from the bootloader and ACTIVATE. Also MD5 against RFC 1321's test vectors, and the
// module's follow-up step (ControllerSlots::followUp()) against what this receiver answers.
// Host-side: pio test -e native -f fork/test_boot_receiver.
#include <unity.h>

#include <algorithm>
#include <string.h>
#include <vector>

#include <UartOtaSlots.cpp>
#include <gm_boot_receiver_logic.h>
#include <gm_slots_logic.cpp> // the code under test, built into this test program

using namespace gm_slots;
namespace ota = gm_uart_ota;
namespace br = gm_boot_receiver;

namespace {

constexpr uint32_t FLASH_BYTES = SECTOR_BASE[SECTOR_COUNT] - SECTOR_BASE[0];
alignas(16) uint8_t g_flash[FLASH_BYTES];

uint8_t *at(uint32_t address) { return g_flash + (address - SECTOR_BASE[0]); }

struct FakeFlash {
    int erases[SECTOR_COUNT] = {};
    std::vector<uint8_t> eraseOrder;
    std::vector<uint32_t> eraseAtWritten; // how far the transfer had got when each erase happened
    const br::Receiver<FakeFlash> *receiver = nullptr;
    int services = 0;
    int failEraseSector = -1;
    bool failProgram = false;
    uint32_t programmedWords = 0;

    const uint8_t *map(uint32_t address) const { return at(address); }
    bool eraseSector(uint8_t sector) {
        service(); // the bootloader keeps the link alive while it waits for the erase
        if (sector == failEraseSector)
            return false;
        memset(at(SECTOR_BASE[sector]), 0xFF, SECTOR_BASE[sector + 1] - SECTOR_BASE[sector]);
        ++erases[sector];
        eraseOrder.push_back(sector);
        eraseAtWritten.push_back(receiver != nullptr ? receiver->written() : 0);
        return true;
    }
    bool programWords(uint32_t address, const uint32_t *words, uint32_t count) {
        if (failProgram)
            return false;
        for (uint32_t i = 0; i < count; ++i) {
            uint32_t word;
            memcpy(&word, at(address + 4 * i), 4);
            word &= words[i]; // flash: programming clears bits, never sets them
            memcpy(at(address + 4 * i), &word, 4);
            ++programmedWords;
            if (word != words[i])
                return false;
        }
        return true;
    }
    uint32_t imageCrc(uint32_t address, uint32_t size) { return crc32Image(at(address), size); }
    void service() { ++services; }
};

const uint32_t *headerAt(uint8_t slot) { return reinterpret_cast<const uint32_t *>(at(SLOT_BASE[slot])); }

void putWord(std::vector<uint8_t> &image, size_t offset, uint32_t value) {
    for (int i = 0; i < 4; ++i)
        image[offset + i] = static_cast<uint8_t>(value >> (8 * i));
}

// A program for `slot`: its vector table first, an image info block at `infoOffset`, pseudo-random bytes elsewhere.
std::vector<uint8_t> makeImage(uint8_t slot, uint32_t size, const char *version, uint8_t infoSlot, uint8_t layout = LAYOUT,
                               long infoOffset = 0x400, uint32_t seed = 1) {
    std::vector<uint8_t> image(size);
    uint32_t x = seed;
    for (uint32_t i = 0; i < size; ++i) {
        x = x * 1103515245u + 12345u;
        image[i] = static_cast<uint8_t>(x >> 16);
    }
    putWord(image, 0, 0x20020000u);
    putWord(image, 4, vectorTableAddress(slot) + 0x201u);
    if (infoOffset >= 0) {
        ImageInfo info{};
        info.magic = IMAGE_INFO_MAGIC;
        info.magicCheck = ~IMAGE_INFO_MAGIC;
        info.infoVersion = IMAGE_INFO_VERSION;
        info.slot = infoSlot;
        info.layout = layout;
        strncpy(info.version, version, sizeof(info.version));
        memcpy(image.data() + infoOffset, &info, sizeof(info));
    }
    return image;
}

void md5Of(const std::vector<uint8_t> &image, uint8_t out[16]) {
    gm_md5::Context md5;
    md5.update(image.data(), image.size());
    md5.finish(out);
}

// Writes a whole slot as an install would leave it, optionally confirmed. Returns the state the bootloader would read.
SlotState placeSlot(uint8_t slot, const std::vector<uint8_t> &image, uint32_t seq, bool confirmed) {
    memset(at(SLOT_BASE[slot]), 0xFF, SLOT_SIZE[slot]);
    HeaderFields f{};
    f.seq = seq;
    f.size = static_cast<uint32_t>(image.size());
    f.imageCrc = crc32Image(image.data(), image.size());
    md5Of(image, f.md5);
    f.slot = slot;
    f.version = "placed";
    uint32_t header[HEADER_WORDS];
    buildHeader(header, f);
    if (confirmed)
        header[H_CONFIRMED] = CONFIRM_VALUE;
    memcpy(at(SLOT_BASE[slot]), header, sizeof(header));
    memcpy(at(vectorTableAddress(slot)), image.data(), image.size());
    return slotState(headerAt(slot), true);
}

void eraseAll() { memset(g_flash, 0xFF, sizeof(g_flash)); }

struct Answer {
    uint8_t cmd;
    uint8_t status;
    uint32_t value;
    size_t length;
};

uint8_t g_out[ota::INFO_RESPONSE_LEN];

Answer ask(br::Receiver<FakeFlash> &rx, const std::vector<uint8_t> &request) {
    memset(g_out, 0xEE, sizeof(g_out));
    const size_t length = rx.handle(request.data(), request.size(), g_out, sizeof(g_out));
    Answer a{0, 0xFF, 0, length};
    if (length >= ota::RESPONSE_LEN) {
        a.cmd = static_cast<uint8_t>(g_out[0] & ~ota::RESPONSE_FLAG);
        a.status = g_out[1];
        a.value = ota::getU32(g_out + 2);
    }
    return a;
}

std::vector<uint8_t> beginRequest(uint32_t size, const uint8_t md5[16]) {
    std::vector<uint8_t> r(ota::BEGIN_LEN);
    r[0] = ota::CMD_BEGIN;
    ota::putU32(r.data() + 1, size);
    memcpy(r.data() + 5, md5, 16);
    return r;
}

std::vector<uint8_t> dataRequest(const std::vector<uint8_t> &image, uint32_t offset) {
    const uint32_t count = std::min<uint32_t>(ota::CHUNK_SIZE, static_cast<uint32_t>(image.size()) - offset);
    std::vector<uint8_t> r(ota::DATA_HEADER_LEN + count);
    r[0] = ota::CMD_DATA;
    ota::putU32(r.data() + 1, offset);
    memcpy(r.data() + ota::DATA_HEADER_LEN, image.data() + offset, count);
    return r;
}

const std::vector<uint8_t> END_REQUEST = {ota::CMD_END};
const std::vector<uint8_t> ABORT_REQUEST = {ota::CMD_ABORT};
const std::vector<uint8_t> INFO_REQUEST = {ota::CMD_INFO};

std::vector<uint8_t> activateRequest(uint8_t slot, const uint8_t md5[16]) {
    std::vector<uint8_t> r(ota::ACTIVATE_LEN);
    ota::encodeActivate(slot, md5, r.data());
    return r;
}

// Every chunk from `from` on, as upstream's sender does it: each answer's value is the next offset.
void sendChunks(br::Receiver<FakeFlash> &rx, const std::vector<uint8_t> &image, uint32_t from = 0) {
    uint32_t offset = from;
    while (offset < image.size()) {
        const Answer a = ask(rx, dataRequest(image, offset));
        TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, a.status);
        TEST_ASSERT_TRUE(a.value > offset);
        offset = a.value;
    }
}

void transfer(br::Receiver<FakeFlash> &rx, const std::vector<uint8_t> &image) {
    uint8_t md5[16];
    md5Of(image, md5);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, beginRequest(static_cast<uint32_t>(image.size()), md5)).status);
    sendChunks(rx, image);
}

// Slot A confirmed with seq 4, slot B empty: the usual start of an update, which goes to B.
struct Fixture {
    FakeFlash flash;
    SlotState states[SLOT_COUNT];
    std::vector<uint8_t> oldA;
    Fixture() {
        eraseAll();
        oldA = makeImage(SLOT_A, 30000, "old", SLOT_A, LAYOUT, 0x400, 99);
        states[SLOT_A] = placeSlot(SLOT_A, oldA, 4, true);
        states[SLOT_B] = slotState(headerAt(SLOT_B), false);
    }
};

std::vector<uint8_t> fromHex(const char *hex) {
    std::vector<uint8_t> out;
    for (size_t i = 0; hex[i] != '\0' && hex[i + 1] != '\0'; i += 2) {
        auto nibble = [](char c) { return static_cast<uint8_t>(c <= '9' ? c - '0' : c - 'a' + 10); };
        out.push_back(static_cast<uint8_t>(nibble(hex[i]) << 4 | nibble(hex[i + 1])));
    }
    return out;
}

} // namespace

void setUp() {}
void tearDown() {}

// ---- MD5 -------------------------------------------------------------------------------------------------------------------
void test_md5_rfc1321_vectors() {
    const char *const cases[][2] = {
        {"", "d41d8cd98f00b204e9800998ecf8427e"},
        {"a", "0cc175b9c0f1b6a831c399e269772661"},
        {"abc", "900150983cd24fb0d6963f7d28e17f72"},
        {"message digest", "f96b697d7cb7938d525a2f31aaf161d0"},
        {"abcdefghijklmnopqrstuvwxyz", "c3fcd3d76192e4007dfb496cca67e13b"},
        {"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789", "d174ab98d277d9f5a5611c2c9f419d9f"},
        {"12345678901234567890123456789012345678901234567890123456789012345678901234567890", "57edf4a22be3c955ac49da2e2107b67a"},
    };
    for (const auto &c : cases) {
        gm_md5::Context md5;
        md5.update(reinterpret_cast<const uint8_t *>(c[0]), strlen(c[0]));
        uint8_t digest[16];
        md5.finish(digest);
        TEST_ASSERT_EQUAL_HEX8_ARRAY(fromHex(c[1]).data(), digest, 16);
    }
}

void test_md5_in_pieces_equals_md5_at_once() {
    const std::vector<uint8_t> data = makeImage(SLOT_A, 5000, "x", SLOT_A);
    uint8_t whole[16];
    md5Of(data, whole);
    gm_md5::Context md5;
    size_t offset = 0;
    for (size_t step = 1; offset < data.size(); step = step * 3 % 97 + 1) {
        const size_t n = std::min(step, data.size() - offset);
        md5.update(data.data() + offset, n);
        offset += n;
    }
    uint8_t pieces[16];
    md5.finish(pieces);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(whole, pieces, 16);
}

// ---- Sectors and the free slot ---------------------------------------------------------------------------------------------
void test_sectors_and_slot_ends() {
    TEST_ASSERT_EQUAL_UINT8(0, sectorOf(0x08000000u));
    TEST_ASSERT_EQUAL_UINT8(0, sectorOf(0x08003FFFu));
    TEST_ASSERT_EQUAL_UINT8(1, sectorOf(0x08004000u));
    TEST_ASSERT_EQUAL_UINT8(4, sectorOf(0x0801FFFFu));
    TEST_ASSERT_EQUAL_UINT8(5, sectorOf(0x08020000u));
    TEST_ASSERT_EQUAL_UINT8(7, sectorOf(0x0807FFFFu));
    TEST_ASSERT_EQUAL_UINT8(SECTOR_COUNT, sectorOf(0x08080000u));
    TEST_ASSERT_EQUAL_UINT8(SECTOR_COUNT, sectorOf(0x07FFFFFFu));
    TEST_ASSERT_EQUAL_UINT8(5, slotLastSector(SLOT_A));
    TEST_ASSERT_EQUAL_UINT8(7, slotLastSector(SLOT_B));
}

void test_free_slot_is_the_one_decide_would_not_start() {
    SlotState s[SLOT_COUNT];
    TEST_ASSERT_EQUAL_UINT8(SLOT_A, freeSlotFor(s)); // nothing can start
    s[SLOT_A].valid = true;
    s[SLOT_A].seq = 4;
    s[SLOT_A].confirmed = true;
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, freeSlotFor(s));
    s[SLOT_B].valid = true;
    s[SLOT_B].seq = 5; // newer, on trial: it starts, so A is free
    TEST_ASSERT_EQUAL_UINT8(SLOT_A, freeSlotFor(s));
    s[SLOT_B].rejected = true;
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, freeSlotFor(s));
    s[SLOT_B].rejected = false;
    s[SLOT_B].bootsUsed = MAX_BOOTS; // would be rejected at the next boot: A starts
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, freeSlotFor(s));
}

void test_last_confirmed_slot() {
    SlotState s[SLOT_COUNT];
    TEST_ASSERT_FALSE(lastConfirmed(s, SLOT_A)); // empty
    s[SLOT_A].valid = true;
    s[SLOT_A].seq = 4;
    s[SLOT_A].confirmed = true;
    TEST_ASSERT_TRUE(lastConfirmed(s, SLOT_A));
    TEST_ASSERT_FALSE(lastConfirmed(s, SLOT_B)); // B is free and empty: the usual update
    s[SLOT_B].valid = true;
    s[SLOT_B].seq = 5; // newer, on trial: it starts, and A is the free slot that must not be written over
    TEST_ASSERT_TRUE(lastConfirmed(s, freeSlotFor(s)));
    s[SLOT_B].confirmed = true; // once B confirms itself, A may go
    TEST_ASSERT_FALSE(lastConfirmed(s, freeSlotFor(s)));
    s[SLOT_B].confirmed = false;
    s[SLOT_A].rejected = true; // a rejected copy is nothing to fall back to
    TEST_ASSERT_FALSE(lastConfirmed(s, SLOT_A));
}

// B runs on trial and A holds the only confirmed image. A transfer into A would erase that fallback with its first chunk,
// before B had proved itself, so BEGIN is refused (bootloader v3 and later).
void test_begin_refuses_to_erase_the_last_confirmed_slot() {
    eraseAll();
    SlotState states[SLOT_COUNT];
    const std::vector<uint8_t> a = makeImage(SLOT_A, 9000, "confirmed", SLOT_A);
    const std::vector<uint8_t> b = makeImage(SLOT_B, 9000, "trial", SLOT_B);
    states[SLOT_A] = placeSlot(SLOT_A, a, 4, true);
    states[SLOT_B] = placeSlot(SLOT_B, b, 5, false);
    FakeFlash flash;
    br::Receiver<FakeFlash> rx(flash, states, BL_VERSION);
    TEST_ASSERT_EQUAL_UINT8(SLOT_A, rx.freeSlot());
    const std::vector<uint8_t> image = makeImage(SLOT_A, 9000, "new", SLOT_A, LAYOUT, 0x400, 5);
    uint8_t md5[16];
    md5Of(image, md5);
    const Answer begin = ask(rx, beginRequest(9000, md5));
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_BEGIN_FAILED, begin.status);
    TEST_ASSERT_EQUAL_UINT32(ota::wire(ota::BeginReason::LastConfirmed), begin.value);
    TEST_ASSERT_FALSE(rx.transferActive());
    TEST_ASSERT_EQUAL(br::After::Reset, rx.after()); // an older module sends no ABORT: leave, and the trial starts again
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_BAD_STATE, ask(rx, dataRequest(image, 0)).status);
    TEST_ASSERT_TRUE(flash.eraseOrder.empty());
    TEST_ASSERT_EQUAL(HeaderCheck::Ok, checkHeader(headerAt(SLOT_A), SLOT_A));
    // The way out the module takes: ACTIVATE the confirmed copy, after which A starts and B is free.
    br::Receiver<FakeFlash> next(flash, states, BL_VERSION);
    md5Of(a, md5);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(next, activateRequest(SLOT_A, md5)).status);
    SlotState after[SLOT_COUNT] = {slotState(headerAt(SLOT_A), true), slotState(headerAt(SLOT_B), true)};
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, freeSlotFor(after));
    TEST_ASSERT_FALSE(lastConfirmed(after, SLOT_B));
}

// ---- A whole update --------------------------------------------------------------------------------------------------------
void test_install_into_slot_b() {
    Fixture f;
    br::Receiver<FakeFlash> rx(f.flash, f.states, BL_VERSION);
    f.flash.receiver = &rx;
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, rx.freeSlot());
    const std::vector<uint8_t> image = makeImage(SLOT_B, 150000, "v0.0.0-g1234567", SLOT_B);
    uint8_t md5[16];
    md5Of(image, md5);
    transfer(rx, image);
    // 7.5 step 3: sector 6 (with the header) at the first chunk, sector 7 at the chunk that reaches 0x08060000.
    TEST_ASSERT_EQUAL(2, static_cast<int>(f.flash.eraseOrder.size()));
    TEST_ASSERT_EQUAL_UINT8(6, f.flash.eraseOrder[0]);
    TEST_ASSERT_EQUAL_UINT8(7, f.flash.eraseOrder[1]);
    TEST_ASSERT_EQUAL_UINT32(0, f.flash.eraseAtWritten[0]);
    TEST_ASSERT_EQUAL_UINT32(127 * 1024, f.flash.eraseAtWritten[1]); // image offset 130048 to 131072 spans 0x08060000
    TEST_ASSERT_EQUAL(0, f.flash.erases[1] + f.flash.erases[2] + f.flash.erases[3] + f.flash.erases[4] + f.flash.erases[5]);
    TEST_ASSERT_EQUAL_HEX32(ERASED, *headerAt(SLOT_B)); // no magic before END

    const int servicesBefore = f.flash.services;
    const Answer end = ask(rx, END_REQUEST);
    TEST_ASSERT_EQUAL_UINT8(ota::CMD_END, end.cmd);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, end.status);
    TEST_ASSERT_EQUAL_UINT32(image.size(), end.value);
    TEST_ASSERT_TRUE(f.flash.services > servicesBefore + 100); // the link was kept up through the MD5
    TEST_ASSERT_EQUAL(br::After::Reset, rx.after());

    const uint32_t *h = headerAt(SLOT_B);
    TEST_ASSERT_EQUAL(HeaderCheck::Ok, checkHeader(h, SLOT_B));
    TEST_ASSERT_EQUAL_UINT32(5, h[H_SEQ]); // one more than the highest in either slot
    TEST_ASSERT_EQUAL_UINT32(image.size(), h[H_SIZE]);
    TEST_ASSERT_EQUAL_HEX32(crc32Image(image.data(), image.size()), h[H_IMAGE_CRC]);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(md5, at(SLOT_BASE[SLOT_B]) + 4 * H_MD5, 16);
    TEST_ASSERT_EQUAL_STRING("v0.0.0-g1234567", reinterpret_cast<const char *>(at(SLOT_BASE[SLOT_B]) + 4 * H_VERSION));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(image.data(), at(vectorTableAddress(SLOT_B)), image.size());
    TEST_ASSERT_EQUAL_HEX32(ERASED, h[H_CONFIRMED]);
    TEST_ASSERT_EQUAL_HEX32(ERASED, h[H_BOOTS]);

    // The next boot: B is the newest valid slot, on trial, first start.
    SlotState after[SLOT_COUNT] = {f.states[SLOT_A], slotState(h, true)};
    const Decision d = decide(after, MODE_IN_BOOTLOADER, 1u << 28); // the bootloader's software reset
    TEST_ASSERT_EQUAL(Action::Start, d.action);
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, d.slot);
    TEST_ASSERT_EQUAL_UINT32(BOOT_CLEAN, d.writes[0].value);

    // After the install only INFO and repeats: a repeated END is OK again, a new BEGIN is refused.
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, END_REQUEST).status);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_BAD_STATE, ask(rx, beginRequest(100, md5)).status);
}

void test_install_into_slot_a_erases_each_sector_once_when_first_reached() {
    eraseAll();
    SlotState states[SLOT_COUNT];
    states[SLOT_A] = slotState(headerAt(SLOT_A), false);
    const std::vector<uint8_t> oldB = makeImage(SLOT_B, 20000, "old", SLOT_B);
    states[SLOT_B] = placeSlot(SLOT_B, oldB, 9, true);
    FakeFlash flash;
    br::Receiver<FakeFlash> rx(flash, states, BL_VERSION);
    flash.receiver = &rx;
    TEST_ASSERT_EQUAL_UINT8(SLOT_A, rx.freeSlot());
    const std::vector<uint8_t> image = makeImage(SLOT_A, 40001, "v-a", SLOT_A); // ends with a part word
    transfer(rx, image);
    TEST_ASSERT_EQUAL(3, static_cast<int>(flash.eraseOrder.size()));
    TEST_ASSERT_EQUAL_UINT8(1, flash.eraseOrder[0]);
    TEST_ASSERT_EQUAL_UINT8(2, flash.eraseOrder[1]);
    TEST_ASSERT_EQUAL_UINT8(3, flash.eraseOrder[2]);
    TEST_ASSERT_EQUAL_UINT32(0, flash.eraseAtWritten[0]);
    TEST_ASSERT_EQUAL_UINT32(15 * 1024, flash.eraseAtWritten[1]); // 0x08008000 is image offset 15872
    TEST_ASSERT_EQUAL_UINT32(31 * 1024, flash.eraseAtWritten[2]); // 0x0800C000 is image offset 32256
    TEST_ASSERT_EQUAL(0, flash.erases[4] + flash.erases[5] + flash.erases[6] + flash.erases[7]);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, END_REQUEST).status);
    TEST_ASSERT_EQUAL(HeaderCheck::Ok, checkHeader(headerAt(SLOT_A), SLOT_A));
    TEST_ASSERT_EQUAL_UINT32(10, headerAt(SLOT_A)[H_SEQ]);
    TEST_ASSERT_EQUAL_HEX32(crc32Image(image.data(), image.size()), headerAt(SLOT_A)[H_IMAGE_CRC]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, at(vectorTableAddress(SLOT_A))[image.size()]); // padding of the last word
    TEST_ASSERT_EQUAL(HeaderCheck::Ok, checkHeader(headerAt(SLOT_B), SLOT_B));  // the other slot untouched
}

void test_duplicate_begin_resumes() {
    Fixture f;
    br::Receiver<FakeFlash> rx(f.flash, f.states, BL_VERSION);
    const std::vector<uint8_t> image = makeImage(SLOT_B, 20000, "v", SLOT_B);
    uint8_t md5[16];
    md5Of(image, md5);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, beginRequest(20000, md5)).status);
    for (uint32_t offset = 0; offset < 10 * 1024; offset += 1024)
        TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, dataRequest(image, offset)).status);
    // The module restarted (or its BEGIN was retransmitted): the same BEGIN is a duplicate.
    const Answer again = ask(rx, beginRequest(20000, md5));
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, again.status);
    TEST_ASSERT_EQUAL_UINT32(10 * 1024, again.value);
    const Answer resync = ask(rx, dataRequest(image, 0));
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_BAD_OFFSET, resync.status);
    TEST_ASSERT_EQUAL_UINT32(10 * 1024, resync.value);
    sendChunks(rx, image, resync.value);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, END_REQUEST).status);
    TEST_ASSERT_EQUAL(1, f.flash.erases[6]);
    TEST_ASSERT_EQUAL(HeaderCheck::Ok, checkHeader(headerAt(SLOT_B), SLOT_B));
}

void test_another_begin_starts_again_and_erases_again() {
    Fixture f;
    br::Receiver<FakeFlash> rx(f.flash, f.states, BL_VERSION);
    const std::vector<uint8_t> first = makeImage(SLOT_B, 20000, "first", SLOT_B, LAYOUT, 0x400, 5);
    uint8_t md5[16];
    md5Of(first, md5);
    ask(rx, beginRequest(20000, md5));
    for (uint32_t offset = 0; offset < 4 * 1024; offset += 1024)
        ask(rx, dataRequest(first, offset));
    const std::vector<uint8_t> second = makeImage(SLOT_B, 18000, "second", SLOT_B, LAYOUT, 0x400, 6);
    transfer(rx, second); // written over the first one's bytes: only works because the sector is erased again
    TEST_ASSERT_EQUAL(2, f.flash.erases[6]);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, END_REQUEST).status);
    TEST_ASSERT_EQUAL_STRING("second", reinterpret_cast<const char *>(at(SLOT_BASE[SLOT_B]) + 4 * H_VERSION));
}

void test_repeated_chunk_is_acknowledged_without_a_second_write() {
    Fixture f;
    br::Receiver<FakeFlash> rx(f.flash, f.states, BL_VERSION);
    const std::vector<uint8_t> image = makeImage(SLOT_B, 5000, "v", SLOT_B);
    uint8_t md5[16];
    md5Of(image, md5);
    ask(rx, beginRequest(5000, md5));
    ask(rx, dataRequest(image, 0));
    const Answer second = ask(rx, dataRequest(image, 1024));
    const uint32_t words = f.flash.programmedWords;
    const Answer repeat = ask(rx, dataRequest(image, 1024)); // the answer to the first copy was lost
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, repeat.status);
    TEST_ASSERT_EQUAL_UINT32(second.value, repeat.value);
    TEST_ASSERT_EQUAL_UINT32(words, f.flash.programmedWords);
    const Answer behind = ask(rx, dataRequest(image, 0)); // two behind: resync
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_BAD_OFFSET, behind.status);
    TEST_ASSERT_EQUAL_UINT32(2048, behind.value);
    const Answer ahead = ask(rx, dataRequest(image, 3072));
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_BAD_OFFSET, ahead.status);
    TEST_ASSERT_EQUAL_UINT32(2048, ahead.value);
}

// A DATA request with `count` bytes of `image` from `offset`, whatever the chunk size or the announced size.
std::vector<uint8_t> rawDataRequest(const std::vector<uint8_t> &image, uint32_t offset, uint32_t count) {
    std::vector<uint8_t> r(ota::DATA_HEADER_LEN + count);
    r[0] = ota::CMD_DATA;
    ota::putU32(r.data() + 1, offset);
    memcpy(r.data() + ota::DATA_HEADER_LEN, image.data() + offset, count);
    return r;
}

void test_data_longer_than_a_chunk_is_malformed_and_writes_nothing() {
    // The link takes datagrams of up to 1040 bytes (gm_boot_link_logic.h), more than a chunk; the receiver's word buffer
    // holds one chunk, so the length check is what keeps a longer payload out of it.
    Fixture f;
    br::Receiver<FakeFlash> rx(f.flash, f.states, BL_VERSION);
    const std::vector<uint8_t> image = makeImage(SLOT_B, 5000, "v", SLOT_B);
    uint8_t md5[16];
    md5Of(image, md5);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, beginRequest(5000, md5)).status);
    const Answer a = ask(rx, rawDataRequest(image, 0, ota::CHUNK_SIZE + 1));
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_MALFORMED, a.status);
    TEST_ASSERT_EQUAL_UINT32(0, a.value);
    TEST_ASSERT_TRUE(f.flash.eraseOrder.empty());
    TEST_ASSERT_EQUAL_UINT32(0, f.flash.programmedWords);
    // Malformed is not a failed write: the transfer goes on, and a full chunk is taken.
    TEST_ASSERT_TRUE(rx.transferActive());
    const Answer full = ask(rx, rawDataRequest(image, 0, ota::CHUNK_SIZE));
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, full.status);
    TEST_ASSERT_EQUAL_UINT32(ota::CHUNK_SIZE, full.value);
}

void test_empty_data_is_malformed_and_writes_nothing() {
    // Without the length check, an empty chunk at offset 0 would pass as a repeat of the (empty) last chunk.
    Fixture f;
    br::Receiver<FakeFlash> rx(f.flash, f.states, BL_VERSION);
    const std::vector<uint8_t> image = makeImage(SLOT_B, 5000, "v", SLOT_B);
    uint8_t md5[16];
    md5Of(image, md5);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, beginRequest(5000, md5)).status);
    const Answer a = ask(rx, rawDataRequest(image, 0, 0));
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_MALFORMED, a.status);
    TEST_ASSERT_EQUAL_UINT32(0, a.value);
    TEST_ASSERT_TRUE(f.flash.eraseOrder.empty());
    TEST_ASSERT_EQUAL_UINT32(0, f.flash.programmedWords);
    TEST_ASSERT_TRUE(rx.transferActive());
}

void test_a_chunk_past_the_announced_size_is_refused_and_writes_nothing() {
    // BEGIN announces 3000 bytes; after two full chunks, 952 remain. A full 1024-byte chunk at 2048 would write past the
    // image, so it is answered BAD_OFFSET with how far the transfer got, and the right-sized last chunk is then taken.
    Fixture f;
    br::Receiver<FakeFlash> rx(f.flash, f.states, BL_VERSION);
    const std::vector<uint8_t> longer = makeImage(SLOT_B, 4096, "v", SLOT_B);
    uint8_t md5[16];
    md5Of(longer, md5); // not checked before END
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, beginRequest(3000, md5)).status);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, rawDataRequest(longer, 0, 1024)).status);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, rawDataRequest(longer, 1024, 1024)).status);
    const size_t erases = f.flash.eraseOrder.size();
    const uint32_t words = f.flash.programmedWords;

    const Answer over = ask(rx, rawDataRequest(longer, 2048, 1024));
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_BAD_OFFSET, over.status);
    TEST_ASSERT_EQUAL_UINT32(2048, over.value);
    TEST_ASSERT_EQUAL_UINT32(erases, f.flash.eraseOrder.size());
    TEST_ASSERT_EQUAL_UINT32(words, f.flash.programmedWords);
    TEST_ASSERT_EQUAL_UINT32(2048, rx.written());

    const Answer last = ask(rx, rawDataRequest(longer, 2048, 952));
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, last.status);
    TEST_ASSERT_EQUAL_UINT32(3000, last.value);
}

void test_a_build_for_the_other_slot_is_refused_before_any_erase() {
    Fixture f;
    br::Receiver<FakeFlash> rx(f.flash, f.states, BL_VERSION);
    const std::vector<uint8_t> image = makeImage(SLOT_A, 20000, "for A", SLOT_A); // B is free
    uint8_t md5[16];
    md5Of(image, md5);
    ask(rx, beginRequest(20000, md5));
    const Answer a = ask(rx, dataRequest(image, 0));
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_WRITE_FAILED, a.status);
    TEST_ASSERT_EQUAL_UINT32(ota::wire(ota::WriteReason::NotForSlot), a.value);
    TEST_ASSERT_TRUE(f.flash.eraseOrder.empty());
    TEST_ASSERT_FALSE(rx.transferActive());
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_BAD_STATE, ask(rx, dataRequest(image, 1024)).status);
    TEST_ASSERT_EQUAL(br::After::Stay, rx.after()); // waits for the sender's ABORT, or 30 s
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, ABORT_REQUEST).status);
    TEST_ASSERT_EQUAL(br::After::Reset, rx.after());
}

void test_begin_refuses_an_image_that_does_not_fit() {
    Fixture f;
    br::Receiver<FakeFlash> rx(f.flash, f.states, BL_VERSION);
    uint8_t md5[16] = {};
    Answer a = ask(rx, beginRequest(imageRoom(SLOT_B) + 1, md5));
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_BEGIN_FAILED, a.status);
    TEST_ASSERT_EQUAL_UINT32(ota::wire(ota::BeginReason::Size), a.value);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_BEGIN_FAILED, ask(rx, beginRequest(0, md5)).status);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, beginRequest(imageRoom(SLOT_B), md5)).status);
    a = ask(rx, std::vector<uint8_t>{ota::CMD_BEGIN, 1, 2});
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_MALFORMED, a.status);
}

void test_end_checks_md5_image_info_slot_and_layout() {
    struct Case {
        uint8_t infoSlot;
        uint8_t layout;
        long infoOffset;
        bool wrongMd5;
        uint32_t reason;
    };
    const Case cases[] = {
        {SLOT_B, LAYOUT, 0x400, true, ota::wire(ota::VerifyReason::Md5)},
        {SLOT_B, LAYOUT, -1, false, ota::wire(ota::VerifyReason::NoImageInfo)},
        {SLOT_A, LAYOUT, 0x400, false, ota::wire(ota::VerifyReason::WrongSlot)},
        {SLOT_B, LAYOUT + 1, 0x400, false, ota::wire(ota::VerifyReason::NewerLayout)},
    };
    for (const Case &c : cases) {
        Fixture f;
        br::Receiver<FakeFlash> rx(f.flash, f.states, BL_VERSION);
        const std::vector<uint8_t> image = makeImage(SLOT_B, 9000, "bad", c.infoSlot, c.layout, c.infoOffset);
        uint8_t md5[16];
        md5Of(image, md5);
        if (c.wrongMd5)
            md5[3] ^= 1;
        ask(rx, beginRequest(9000, md5));
        sendChunks(rx, image);
        const Answer end = ask(rx, END_REQUEST);
        TEST_ASSERT_EQUAL_UINT8(ota::STATUS_VERIFY_FAILED, end.status);
        TEST_ASSERT_EQUAL_UINT32(c.reason, end.value);
        TEST_ASSERT_EQUAL_HEX32(ERASED, *headerAt(SLOT_B)); // no magic: the slot stays invalid
        TEST_ASSERT_EQUAL(br::After::Reset, rx.after());    // and the bootloader leaves for the newest valid slot
        TEST_ASSERT_EQUAL(HeaderCheck::Ok, checkHeader(headerAt(SLOT_A), SLOT_A));
    }
}

void test_end_before_the_last_chunk_is_bad_state() {
    Fixture f;
    br::Receiver<FakeFlash> rx(f.flash, f.states, BL_VERSION);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_BAD_STATE, ask(rx, END_REQUEST).status);
    const std::vector<uint8_t> image = makeImage(SLOT_B, 3000, "v", SLOT_B);
    uint8_t md5[16];
    md5Of(image, md5);
    ask(rx, beginRequest(3000, md5));
    ask(rx, dataRequest(image, 0));
    const Answer end = ask(rx, END_REQUEST);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_BAD_STATE, end.status);
    TEST_ASSERT_EQUAL_UINT32(1024, end.value);
    TEST_ASSERT_EQUAL(br::After::Stay, rx.after());
}

void test_erase_and_write_failures_end_the_transfer() {
    {
        Fixture f;
        f.flash.failEraseSector = 6;
        br::Receiver<FakeFlash> rx(f.flash, f.states, BL_VERSION);
        const std::vector<uint8_t> image = makeImage(SLOT_B, 3000, "v", SLOT_B);
        uint8_t md5[16];
        md5Of(image, md5);
        ask(rx, beginRequest(3000, md5));
        const Answer a = ask(rx, dataRequest(image, 0));
        TEST_ASSERT_EQUAL_UINT8(ota::STATUS_WRITE_FAILED, a.status);
        TEST_ASSERT_EQUAL_UINT32(ota::wire(ota::WriteReason::Erase), a.value);
        TEST_ASSERT_FALSE(rx.transferActive());
    }
    {
        Fixture f;
        f.flash.failProgram = true;
        br::Receiver<FakeFlash> rx(f.flash, f.states, BL_VERSION);
        const std::vector<uint8_t> image = makeImage(SLOT_B, 3000, "v", SLOT_B);
        uint8_t md5[16];
        md5Of(image, md5);
        ask(rx, beginRequest(3000, md5));
        const Answer a = ask(rx, dataRequest(image, 0));
        TEST_ASSERT_EQUAL_UINT8(ota::STATUS_WRITE_FAILED, a.status);
        TEST_ASSERT_EQUAL_UINT32(ota::wire(ota::WriteReason::Program), a.value);
    }
}

void test_a_chunk_that_is_not_whole_words_is_refused_unless_last() {
    Fixture f;
    br::Receiver<FakeFlash> rx(f.flash, f.states, BL_VERSION);
    const std::vector<uint8_t> image = makeImage(SLOT_B, 3000, "v", SLOT_B);
    uint8_t md5[16];
    md5Of(image, md5);
    ask(rx, beginRequest(3000, md5));
    std::vector<uint8_t> odd = dataRequest(image, 0);
    odd.resize(odd.size() - 1); // 1023 bytes, not the last chunk
    const Answer a = ask(rx, odd);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_WRITE_FAILED, a.status);
    TEST_ASSERT_EQUAL_UINT32(ota::wire(ota::WriteReason::Alignment), a.value);
}

void test_data_without_a_transfer_and_unknown_commands() {
    Fixture f;
    br::Receiver<FakeFlash> rx(f.flash, f.states, BL_VERSION);
    const std::vector<uint8_t> image = makeImage(SLOT_B, 3000, "v", SLOT_B);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_BAD_STATE, ask(rx, dataRequest(image, 0)).status);
    TEST_ASSERT_EQUAL_UINT32(0, ask(rx, std::vector<uint8_t>{0x07}).length);
    TEST_ASSERT_EQUAL_UINT32(0, rx.handle(nullptr, 1, g_out, sizeof(g_out)));
    TEST_ASSERT_EQUAL_UINT32(0, rx.handle(INFO_REQUEST.data(), 1, g_out, ota::INFO_RESPONSE_LEN - 1));
}

// ---- INFO from the bootloader ----------------------------------------------------------------------------------------------
void test_info_from_the_bootloader() {
    Fixture f;
    br::Receiver<FakeFlash> rx(f.flash, f.states, BL_VERSION);
    const Answer a = ask(rx, INFO_REQUEST);
    TEST_ASSERT_EQUAL_UINT32(ota::INFO_RESPONSE_LEN, a.length);
    ota::InfoAnswer info;
    TEST_ASSERT_TRUE(ota::decodeInfo(g_out, a.length, info));
    TEST_ASSERT_EQUAL_UINT8(ota::WHO_BOOTLOADER, info.who);
    TEST_ASSERT_EQUAL_UINT8(ota::SLOT_NONE, info.running);
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, info.free);
    TEST_ASSERT_EQUAL_UINT32(BL_VERSION, info.bootloaderVersion);
    TEST_ASSERT_TRUE(info.slots[SLOT_A].valid);
    TEST_ASSERT_TRUE(info.slots[SLOT_A].confirmed);
    TEST_ASSERT_FALSE(info.slots[SLOT_A].rejected);
    TEST_ASSERT_EQUAL_UINT32(4, info.slots[SLOT_A].seq);
    TEST_ASSERT_EQUAL_UINT32(f.oldA.size(), info.slots[SLOT_A].size);
    uint8_t md5[16];
    md5Of(f.oldA, md5);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(md5, info.slots[SLOT_A].md5, 16);
    TEST_ASSERT_EQUAL_STRING("placed", info.slots[SLOT_A].version);
    TEST_ASSERT_FALSE(info.slots[SLOT_B].valid);
    TEST_ASSERT_EQUAL_UINT32(0, info.slots[SLOT_B].seq);
}

void test_info_reports_the_free_slot_invalid_from_its_first_erase() {
    eraseAll();
    SlotState states[SLOT_COUNT];
    const std::vector<uint8_t> a = makeImage(SLOT_A, 9000, "a", SLOT_A);
    const std::vector<uint8_t> b = makeImage(SLOT_B, 9000, "b", SLOT_B);
    states[SLOT_A] = placeSlot(SLOT_A, a, 7, true);
    states[SLOT_B] = placeSlot(SLOT_B, b, 3, true); // older: B is free
    FakeFlash flash;
    br::Receiver<FakeFlash> rx(flash, states, BL_VERSION);
    ota::InfoAnswer info;
    ask(rx, INFO_REQUEST);
    TEST_ASSERT_TRUE(ota::decodeInfo(g_out, ota::INFO_RESPONSE_LEN, info));
    TEST_ASSERT_TRUE(info.slots[SLOT_B].valid);
    const std::vector<uint8_t> image = makeImage(SLOT_B, 9000, "new", SLOT_B, LAYOUT, 0x400, 77);
    uint8_t md5[16];
    md5Of(image, md5);
    ask(rx, beginRequest(9000, md5));
    ask(rx, INFO_REQUEST);
    TEST_ASSERT_TRUE(ota::decodeInfo(g_out, ota::INFO_RESPONSE_LEN, info));
    TEST_ASSERT_TRUE(info.slots[SLOT_B].valid); // BEGIN erases nothing
    ask(rx, dataRequest(image, 0));
    ask(rx, INFO_REQUEST);
    TEST_ASSERT_TRUE(ota::decodeInfo(g_out, ota::INFO_RESPONSE_LEN, info));
    TEST_ASSERT_FALSE(info.slots[SLOT_B].valid);
    sendChunks(rx, image, 1024);
    ask(rx, END_REQUEST);
    ask(rx, INFO_REQUEST);
    TEST_ASSERT_TRUE(ota::decodeInfo(g_out, ota::INFO_RESPONSE_LEN, info));
    TEST_ASSERT_TRUE(info.slots[SLOT_B].valid);
    TEST_ASSERT_FALSE(info.slots[SLOT_B].confirmed);
    TEST_ASSERT_EQUAL_UINT32(8, info.slots[SLOT_B].seq);
    TEST_ASSERT_EQUAL_STRING("new", info.slots[SLOT_B].version);
}

// ---- ACTIVATE (D8) --------------------------------------------------------------------------------------------------------
void test_activate_switches_back_to_a_confirmed_copy() {
    eraseAll();
    SlotState states[SLOT_COUNT];
    const std::vector<uint8_t> a = makeImage(SLOT_A, 9000, "older", SLOT_A);
    const std::vector<uint8_t> b = makeImage(SLOT_B, 9000, "newer", SLOT_B);
    states[SLOT_A] = placeSlot(SLOT_A, a, 4, true);
    states[SLOT_B] = placeSlot(SLOT_B, b, 5, true);
    FakeFlash flash;
    br::Receiver<FakeFlash> rx(flash, states, BL_VERSION);
    uint8_t md5[16];
    md5Of(a, md5);
    const Answer answer = ask(rx, activateRequest(SLOT_A, md5));
    TEST_ASSERT_EQUAL_UINT8(ota::CMD_ACTIVATE, answer.cmd);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, answer.status);
    TEST_ASSERT_EQUAL_UINT32(6, answer.value);
    TEST_ASSERT_EQUAL(br::After::Reset, rx.after());
    TEST_ASSERT_EQUAL_UINT32(6, headerAt(SLOT_A)[H_ACTIVATIONS]);
    TEST_ASSERT_EQUAL_HEX32(~6u, headerAt(SLOT_A)[H_ACTIVATIONS + 1]);
    TEST_ASSERT_TRUE(flash.eraseOrder.empty()); // no erase, no transfer
    SlotState after[SLOT_COUNT] = {slotState(headerAt(SLOT_A), true), slotState(headerAt(SLOT_B), true)};
    const Decision d = decide(after, MODE_IN_BOOTLOADER, 1u << 28);
    TEST_ASSERT_EQUAL(Action::Start, d.action);
    TEST_ASSERT_EQUAL_UINT8(SLOT_A, d.slot);
    TEST_ASSERT_EQUAL_UINT8(0, d.writeCount); // confirmed: no trial
    // A second activation goes to the next pair.
    br::Receiver<FakeFlash> again(flash, after, BL_VERSION);
    md5Of(b, md5);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(again, activateRequest(SLOT_B, md5)).status);
    TEST_ASSERT_EQUAL_UINT32(7, headerAt(SLOT_B)[H_ACTIVATIONS]);
}

void test_activate_refusals() {
    eraseAll();
    SlotState states[SLOT_COUNT];
    const std::vector<uint8_t> a = makeImage(SLOT_A, 9000, "a", SLOT_A);
    const std::vector<uint8_t> b = makeImage(SLOT_B, 9000, "b", SLOT_B);
    states[SLOT_A] = placeSlot(SLOT_A, a, 4, true);
    states[SLOT_B] = placeSlot(SLOT_B, b, 5, false); // on trial
    uint8_t md5A[16];
    uint8_t md5B[16];
    md5Of(a, md5A);
    md5Of(b, md5B);
    FakeFlash flash;
    {
        br::Receiver<FakeFlash> rx(flash, states, BL_VERSION);
        Answer r = ask(rx, activateRequest(SLOT_B, md5B));
        TEST_ASSERT_EQUAL_UINT8(ota::STATUS_BAD_STATE, r.status);
        TEST_ASSERT_EQUAL_UINT32(ota::wire(ota::ActivateReason::NotConfirmed), r.value);
        r = ask(rx, activateRequest(SLOT_A, md5B));
        TEST_ASSERT_EQUAL_UINT32(ota::wire(ota::ActivateReason::OtherMd5), r.value);
        r = ask(rx, std::vector<uint8_t>{ota::CMD_ACTIVATE, 0});
        TEST_ASSERT_EQUAL_UINT8(ota::STATUS_MALFORMED, r.status);
        r = ask(rx, activateRequest(2, md5A));
        TEST_ASSERT_EQUAL_UINT8(ota::STATUS_MALFORMED, r.status);
        TEST_ASSERT_EQUAL(br::After::Stay, rx.after());
        // B runs on trial and A holds the only confirmed image, so no transfer into A starts.
        TEST_ASSERT_EQUAL_UINT32(ota::wire(ota::BeginReason::LastConfirmed), ask(rx, beginRequest(100, md5A)).value);
    }
    {
        SlotState bothConfirmed[SLOT_COUNT] = {states[SLOT_A], states[SLOT_B]};
        bothConfirmed[SLOT_B].confirmed = true;
        br::Receiver<FakeFlash> rx(flash, bothConfirmed, BL_VERSION);
        TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, beginRequest(100, md5A)).status); // a transfer is under way
        TEST_ASSERT_EQUAL_UINT32(ota::wire(ota::ActivateReason::TransferRunning), ask(rx, activateRequest(SLOT_A, md5A)).value);
    }
    {
        SlotState rejected[SLOT_COUNT] = {states[SLOT_A], states[SLOT_B]};
        rejected[SLOT_B].confirmed = true;
        rejected[SLOT_B].rejected = true;
        br::Receiver<FakeFlash> rx(flash, rejected, BL_VERSION);
        TEST_ASSERT_EQUAL_UINT32(ota::wire(ota::ActivateReason::Rejected), ask(rx, activateRequest(SLOT_B, md5B)).value);
        SlotState invalid[SLOT_COUNT] = {states[SLOT_A], SlotState{}};
        br::Receiver<FakeFlash> rx2(flash, invalid, BL_VERSION);
        TEST_ASSERT_EQUAL_UINT32(ota::wire(ota::ActivateReason::NotValid), ask(rx2, activateRequest(SLOT_B, md5B)).value);
    }
    {
        uint32_t *words = reinterpret_cast<uint32_t *>(at(SLOT_BASE[SLOT_A]));
        for (uint8_t pair = 0; pair < ACTIVATION_PAIRS; ++pair) { // every pair used (one of them torn)
            words[H_ACTIVATIONS + 2 * pair] = 10u + pair;
            words[H_ACTIVATIONS + 2 * pair + 1] = pair == 3 ? ERASED : ~(10u + pair);
        }
        SlotState full[SLOT_COUNT] = {slotState(words, true), states[SLOT_B]};
        br::Receiver<FakeFlash> rx(flash, full, BL_VERSION);
        TEST_ASSERT_EQUAL_UINT32(ota::wire(ota::ActivateReason::NoActivationLeft), ask(rx, activateRequest(SLOT_A, md5A)).value);
    }
}

void test_activate_skips_a_torn_pair() {
    eraseAll();
    SlotState states[SLOT_COUNT];
    const std::vector<uint8_t> a = makeImage(SLOT_A, 9000, "a", SLOT_A);
    const std::vector<uint8_t> b = makeImage(SLOT_B, 9000, "b", SLOT_B);
    placeSlot(SLOT_A, a, 4, true);
    uint32_t *words = reinterpret_cast<uint32_t *>(at(SLOT_BASE[SLOT_A]));
    words[H_ACTIVATIONS] = 6; // a power cut left the first pair torn: ignored
    states[SLOT_A] = slotState(words, true);
    states[SLOT_B] = placeSlot(SLOT_B, b, 5, true);
    FakeFlash flash;
    br::Receiver<FakeFlash> rx(flash, states, BL_VERSION);
    uint8_t md5[16];
    md5Of(a, md5);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, activateRequest(SLOT_A, md5)).status);
    TEST_ASSERT_EQUAL_UINT32(6, words[H_ACTIVATIONS + 2]);
    TEST_ASSERT_EQUAL_UINT32(6, effectiveSeq(words));
}

void test_abort_drops_the_transfer_and_leaves() {
    Fixture f;
    br::Receiver<FakeFlash> rx(f.flash, f.states, BL_VERSION);
    const std::vector<uint8_t> image = makeImage(SLOT_B, 9000, "v", SLOT_B);
    uint8_t md5[16];
    md5Of(image, md5);
    ask(rx, beginRequest(9000, md5));
    ask(rx, dataRequest(image, 0));
    const Answer a = ask(rx, ABORT_REQUEST);
    TEST_ASSERT_EQUAL_UINT8(ota::CMD_ABORT, a.cmd);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, a.status);
    TEST_ASSERT_FALSE(rx.transferActive());
    TEST_ASSERT_EQUAL(br::After::Reset, rx.after());
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_BAD_STATE, ask(rx, dataRequest(image, 1024)).status);
    TEST_ASSERT_EQUAL_HEX32(ERASED, *headerAt(SLOT_B));
}

// ---- The module's follow-up against this receiver (T-37) -------------------------------------------------------------------
namespace {

// What the follow-up does with the bootloader's INFO answer, as ControllerSlots::followUp() does it.
ota::FollowUpStep followUpStepFor(br::Receiver<FakeFlash> &rx, bool abortSent) {
    const Answer a = ask(rx, INFO_REQUEST);
    TEST_ASSERT_EQUAL_UINT32(ota::INFO_RESPONSE_LEN, a.length);
    ota::InfoAnswer info;
    TEST_ASSERT_TRUE(ota::decodeInfo(g_out, a.length, info));
    TEST_ASSERT_EQUAL_UINT8(ota::WHO_BOOTLOADER, info.who);
    return ota::followUpStep(info, abortSent);
}

SlotState stateOf(uint8_t slot) { return slotState(headerAt(slot), checkHeader(headerAt(slot), slot) == HeaderCheck::Ok); }

} // namespace

void test_follow_up_abort_ends_the_wait_after_a_refused_activate() {
    // B runs, the module went back to the build in A, and every activation pair of A is used, so the bootloader refuses
    // ACTIVATE and waits for the next request.
    eraseAll();
    SlotState states[SLOT_COUNT];
    const std::vector<uint8_t> a = makeImage(SLOT_A, 9000, "a", SLOT_A);
    const std::vector<uint8_t> b = makeImage(SLOT_B, 9000, "b", SLOT_B);
    placeSlot(SLOT_A, a, 4, true);
    uint32_t *words = reinterpret_cast<uint32_t *>(at(SLOT_BASE[SLOT_A]));
    for (uint8_t pair = 0; pair < ACTIVATION_PAIRS; ++pair) {
        words[H_ACTIVATIONS + 2 * pair] = 10u + pair;
        words[H_ACTIVATIONS + 2 * pair + 1] = ~(10u + pair);
    }
    states[SLOT_A] = slotState(words, true);
    states[SLOT_B] = placeSlot(SLOT_B, b, 20, true); // newer than A's last activation (17)
    FakeFlash flash;
    br::Receiver<FakeFlash> rx(flash, states, BL_VERSION);
    TEST_ASSERT_EQUAL_UINT8(SLOT_A, rx.freeSlot());
    uint8_t md5[16];
    md5Of(a, md5);
    TEST_ASSERT_EQUAL_UINT32(ota::wire(ota::ActivateReason::NoActivationLeft), ask(rx, activateRequest(SLOT_A, md5)).value);
    TEST_ASSERT_EQUAL(br::After::Stay, rx.after()); // each request, INFO included, restarts the 30 s give-up
    TEST_ASSERT_EQUAL(ota::FollowUpStep::Abort, followUpStepFor(rx, false));
    TEST_ASSERT_EQUAL(br::After::Stay, rx.after()); // INFO alone never ends the wait
    const Answer abort = ask(rx, ABORT_REQUEST);
    TEST_ASSERT_EQUAL_UINT8(ota::CMD_ABORT, abort.cmd);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, abort.status);
    TEST_ASSERT_EQUAL(br::After::Reset, rx.after()); // it leaves 100 ms later (boot_update.cpp)
    TEST_ASSERT_TRUE(flash.eraseOrder.empty());
    TEST_ASSERT_EQUAL_UINT32(0, flash.programmedWords);
    // The reset that follows starts B again, as the give-up would have 30 s after the last request.
    SlotState after[SLOT_COUNT] = {stateOf(SLOT_A), stateOf(SLOT_B)};
    const Decision d = decide(after, MODE_IN_BOOTLOADER, 1u << 28);
    TEST_ASSERT_EQUAL(Action::Start, d.action);
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, d.slot);
}

void test_follow_up_abort_after_a_cut_transfer_starts_the_old_slot() {
    // The transfer to B stopped after its first chunk (the module gave up, or END went unanswered): B is invalid.
    Fixture f;
    br::Receiver<FakeFlash> rx(f.flash, f.states, BL_VERSION);
    const std::vector<uint8_t> image = makeImage(SLOT_B, 9000, "v", SLOT_B);
    uint8_t md5[16];
    md5Of(image, md5);
    ask(rx, beginRequest(9000, md5));
    ask(rx, dataRequest(image, 0));
    TEST_ASSERT_EQUAL(ota::FollowUpStep::Abort, followUpStepFor(rx, false));
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, ABORT_REQUEST).status);
    TEST_ASSERT_EQUAL(br::After::Reset, rx.after());
    SlotState after[SLOT_COUNT] = {stateOf(SLOT_A), stateOf(SLOT_B)};
    TEST_ASSERT_FALSE(after[SLOT_B].valid);
    const Decision d = decide(after, MODE_IN_BOOTLOADER, 1u << 28);
    TEST_ASSERT_EQUAL(Action::Start, d.action);
    TEST_ASSERT_EQUAL_UINT8(SLOT_A, d.slot);
}

void test_follow_up_abort_never_undoes_an_install() {
    // If an INFO slipped in between END's answer and the bootloader's reset, the ABORT that follows changes nothing.
    Fixture f;
    br::Receiver<FakeFlash> rx(f.flash, f.states, BL_VERSION);
    const std::vector<uint8_t> image = makeImage(SLOT_B, 9000, "new", SLOT_B);
    transfer(rx, image);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, END_REQUEST).status);
    const uint32_t words = f.flash.programmedWords;
    TEST_ASSERT_EQUAL(ota::FollowUpStep::Abort, followUpStepFor(rx, false));
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, ABORT_REQUEST).status);
    TEST_ASSERT_EQUAL(br::After::Reset, rx.after());
    TEST_ASSERT_EQUAL_UINT32(words, f.flash.programmedWords);
    TEST_ASSERT_EQUAL(HeaderCheck::Ok, checkHeader(headerAt(SLOT_B), SLOT_B));
    SlotState after[SLOT_COUNT] = {stateOf(SLOT_A), stateOf(SLOT_B)};
    const Decision d = decide(after, MODE_IN_BOOTLOADER, 1u << 28);
    TEST_ASSERT_EQUAL(Action::Start, d.action);
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, d.slot); // the installed build starts on trial
}

void test_follow_up_never_aborts_a_bootloader_with_no_valid_slot() {
    // With no valid slot the bootloader waits for good (8.1): the module's check at start sends it the slot A build
    // (planUpdate(), tested in test_uart_ota_slots). After a failed install the follow-up leaves it alone: an ABORT would only
    // reset it into the same wait.
    eraseAll();
    SlotState states[SLOT_COUNT] = {stateOf(SLOT_A), stateOf(SLOT_B)};
    FakeFlash flash;
    br::Receiver<FakeFlash> rx(flash, states, BL_VERSION);
    TEST_ASSERT_EQUAL(ota::FollowUpStep::Pause, followUpStepFor(rx, false));
    TEST_ASSERT_EQUAL(br::After::Stay, rx.after());
    TEST_ASSERT_EQUAL(Action::Wait, decide(states, MODE_IN_BOOTLOADER, 1u << 28).action);
}

// ---- The module's fallback after a refused ACTIVATE, against this receiver (T-76) -----------------------------------------
namespace {

ota::InfoAnswer infoFrom(br::Receiver<FakeFlash> &rx) {
    const Answer a = ask(rx, INFO_REQUEST);
    TEST_ASSERT_EQUAL_UINT32(ota::INFO_RESPONSE_LEN, a.length);
    ota::InfoAnswer info;
    TEST_ASSERT_TRUE(ota::decodeInfo(g_out, a.length, info));
    return info;
}

// Slot A holds `a`, confirmed, with every activation pair used; B holds `b` with a newer sequence number, so B starts and A
// is the free slot. The module carries `a` for slot A.
void spendSlotA(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b, bool bConfirmed, SlotState states[SLOT_COUNT]) {
    eraseAll();
    placeSlot(SLOT_A, a, 4, true);
    uint32_t *words = reinterpret_cast<uint32_t *>(at(SLOT_BASE[SLOT_A]));
    for (uint8_t pair = 0; pair < ACTIVATION_PAIRS; ++pair) {
        words[H_ACTIVATIONS + 2 * pair] = 10u + pair;
        words[H_ACTIVATIONS + 2 * pair + 1] = ~(10u + pair);
    }
    states[SLOT_A] = slotState(words, true);
    states[SLOT_B] = placeSlot(SLOT_B, b, 20, bConfirmed); // newer than A's last activation (17)
}

} // namespace

void test_fallback_transfer_renews_a_spent_slot() {
    // B runs, the module went back to the build in A for the ninth time. The module asks INFO, plans, sends ACTIVATE, is
    // refused, and sends the build into A at once.
    SlotState states[SLOT_COUNT];
    const std::vector<uint8_t> a = makeImage(SLOT_A, 9000, "a", SLOT_A);
    const std::vector<uint8_t> b = makeImage(SLOT_B, 9000, "b", SLOT_B);
    spendSlotA(a, b, true, states);
    FakeFlash flash;
    br::Receiver<FakeFlash> rx(flash, states, BL_VERSION);
    flash.receiver = &rx;
    uint8_t bundle[SLOT_COUNT][16];
    md5Of(a, bundle[SLOT_A]);
    md5Of(makeImage(SLOT_B, 9000, "a", SLOT_B), bundle[SLOT_B]);

    const ota::InfoAnswer before = infoFrom(rx);
    const ota::Plan plan = ota::planUpdate(before, bundle);
    TEST_ASSERT_EQUAL(ota::PlanKind::Activate, plan.kind);
    TEST_ASSERT_EQUAL_UINT8(SLOT_A, plan.slot);
    ota::SpentSlot spent;
    TEST_ASSERT_EQUAL(ota::ActivateStep::Activate, ota::activateStep(before, plan.slot, spent));
    std::vector<uint8_t> request = activateRequest(SLOT_A, bundle[SLOT_A]);
    TEST_ASSERT_EQUAL_UINT32(ota::wire(ota::ActivateReason::NoActivationLeft), ask(rx, request).value);
    TEST_ASSERT_EQUAL(ota::Refusal::NoActivationLeft, ota::refusalOf(g_out, ota::WHO_BOOTLOADER));
    TEST_ASSERT_EQUAL(br::After::Stay, rx.after()); // it still waits, so the BEGIN needs no reset
    spent = ota::spentSlot(before, plan.slot);
    TEST_ASSERT_EQUAL(ota::ActivateStep::Send, ota::activateStep(before, plan.slot, spent));

    // The same build into the same slot: BEGIN is taken, the transfer erases A's header with its first chunk, END installs.
    transfer(rx, a);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, END_REQUEST).status);
    TEST_ASSERT_EQUAL(HeaderCheck::Ok, checkHeader(headerAt(SLOT_A), SLOT_A));
    for (uint8_t word = 0; word < 2 * ACTIVATION_PAIRS; ++word)
        TEST_ASSERT_EQUAL_HEX32(ERASED, headerAt(SLOT_A)[H_ACTIVATIONS + word]); // all eight pairs free again
    TEST_ASSERT_EQUAL_UINT32(21, headerAt(SLOT_A)[H_SEQ]);

    // At the next start INFO shows A written again, so the module forgets the record.
    SlotState after[SLOT_COUNT] = {stateOf(SLOT_A), stateOf(SLOT_B)};
    FakeFlash flash2;
    br::Receiver<FakeFlash> rx2(flash2, after, BL_VERSION);
    const ota::InfoAnswer now = infoFrom(rx2);
    TEST_ASSERT_FALSE(ota::stillSpent(spent, now));
    TEST_ASSERT_EQUAL(ota::ActivateStep::Activate, ota::activateStep(now, SLOT_A, spent));
    // Once the rewritten A has confirmed itself, an ACTIVATE of it is taken again.
    uint32_t confirm = CONFIRM_VALUE;
    TEST_ASSERT_TRUE(flash2.programWords(SLOT_BASE[SLOT_A] + 4 * H_CONFIRMED, &confirm, 1));
    SlotState confirmed[SLOT_COUNT] = {stateOf(SLOT_A), stateOf(SLOT_B)};
    FakeFlash flash3;
    br::Receiver<FakeFlash> rx3(flash3, confirmed, BL_VERSION);
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx3, request).status);
}

void test_fallback_never_sends_into_the_only_confirmed_build() {
    // B runs on trial: A, spent, is the only confirmed build. The module does not send, and the bootloader would refuse.
    SlotState states[SLOT_COUNT];
    const std::vector<uint8_t> a = makeImage(SLOT_A, 9000, "a", SLOT_A);
    const std::vector<uint8_t> b = makeImage(SLOT_B, 9000, "b", SLOT_B);
    spendSlotA(a, b, false, states);
    FakeFlash flash;
    br::Receiver<FakeFlash> rx(flash, states, BL_VERSION);
    uint8_t md5A[16];
    md5Of(a, md5A);
    const ota::InfoAnswer before = infoFrom(rx);
    TEST_ASSERT_EQUAL_UINT8(SLOT_A, before.free);
    TEST_ASSERT_EQUAL_UINT32(ota::wire(ota::ActivateReason::NoActivationLeft), ask(rx, activateRequest(SLOT_A, md5A)).value);
    TEST_ASSERT_EQUAL(ota::ActivateStep::Wait, ota::activateStep(before, SLOT_A, ota::spentSlot(before, SLOT_A)));
    const Answer begin = ask(rx, beginRequest(static_cast<uint32_t>(a.size()), md5A));
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_BEGIN_FAILED, begin.status);
    TEST_ASSERT_EQUAL_UINT32(ota::wire(ota::BeginReason::LastConfirmed), begin.value);
    TEST_ASSERT_TRUE(flash.eraseOrder.empty());
}

// ---- The boot that rejects a slot (T-70) -----------------------------------------------------------------------------------
// Slot A is on its first trial with two failures and the watchdog has just reset it a third time; B is empty. This boot
// rejects A and waits for the module, so its INFO has to show what it just wrote.
void spendTrial(const std::vector<uint8_t> &a, SlotState states[SLOT_COUNT]) {
    eraseAll();
    placeSlot(SLOT_A, a, 4, false);
    uint32_t *words = reinterpret_cast<uint32_t *>(at(SLOT_BASE[SLOT_A]));
    words[H_BOOTS] = BOOT_CLEAN;
    words[H_BOOTS + 1] = BOOT_FAILURE;
    words[H_BOOTS + 2] = BOOT_FAILURE;
    states[SLOT_A] = slotState(words, true);
    states[SLOT_B] = slotState(headerAt(SLOT_B), false);
}

void test_the_boot_that_rejects_a_slot_reports_it_rejected() {
    const std::vector<uint8_t> a = makeImage(SLOT_A, 9000, "a", SLOT_A);
    SlotState states[SLOT_COUNT];
    spendTrial(a, states);
    FakeFlash flash;
    const uint32_t *const headers[SLOT_COUNT] = {headerAt(SLOT_A), headerAt(SLOT_B)};
    const Decision d = decideAndWrite(states, headers, MODE_NONE, 1u << 29, [&flash](const FlagWrite &write) {
        flash.programWords(SLOT_BASE[write.slot] + 4 * write.word, &write.value, 1);
    });
    TEST_ASSERT_EQUAL(Action::Wait, d.action);

    br::Receiver<FakeFlash> rx(flash, states, BL_VERSION);
    const ota::InfoAnswer info = infoFrom(rx);
    TEST_ASSERT_TRUE(info.slots[SLOT_A].rejected);
    TEST_ASSERT_EQUAL_UINT8(ota::REJECTED_CRASHED, info.slots[SLOT_A].rejectReason);
    TEST_ASSERT_EQUAL_UINT8(SLOT_A, info.free); // nothing can start, so an update goes to A
    // The module with the build that was just rejected does not send it again.
    uint8_t bundle[SLOT_COUNT][16];
    md5Of(a, bundle[SLOT_A]);
    md5Of(makeImage(SLOT_B, 9000, "a", SLOT_B), bundle[SLOT_B]);
    TEST_ASSERT_EQUAL(ota::PlanKind::Rejected, ota::planUpdate(info, bundle).kind);
}

void test_a_rejection_that_was_not_written_is_not_reported() {
    SlotState states[SLOT_COUNT];
    spendTrial(makeImage(SLOT_A, 9000, "a", SLOT_A), states);
    const uint32_t *const headers[SLOT_COUNT] = {headerAt(SLOT_A), headerAt(SLOT_B)};
    int writes = 0;
    decideAndWrite(states, headers, MODE_NONE, 1u << 29, [&writes](const FlagWrite &) { ++writes; }); // flash takes none
    TEST_ASSERT_EQUAL_INT(1, writes);
    TEST_ASSERT_TRUE(states[SLOT_A].valid);
    TEST_ASSERT_FALSE(states[SLOT_A].rejected);
}

// ---- The module's follow-up after a refused switch back, against this receiver (T-79) -------------------------------------
void test_follow_up_after_a_refused_switch_back_starts_the_trial() {
    // B runs another build on trial; A, spent, holds the only confirmed build; the module carries a third build. The module
    // switches back to A before it sends, the bootloader refuses, and the follow-up watches B and ends the wait.
    SlotState states[SLOT_COUNT];
    const std::vector<uint8_t> a = makeImage(SLOT_A, 9000, "a", SLOT_A);
    const std::vector<uint8_t> b = makeImage(SLOT_B, 9000, "b", SLOT_B);
    spendSlotA(a, b, false, states);
    FakeFlash flash;
    br::Receiver<FakeFlash> rx(flash, states, BL_VERSION);
    uint8_t bundle[SLOT_COUNT][16];
    md5Of(makeImage(SLOT_A, 9000, "c", SLOT_A), bundle[SLOT_A]);
    md5Of(makeImage(SLOT_B, 9000, "c", SLOT_B), bundle[SLOT_B]);

    const ota::InfoAnswer before = infoFrom(rx);
    const ota::Plan plan = ota::planUpdate(before, bundle);
    TEST_ASSERT_EQUAL(ota::PlanKind::Revert, plan.kind);
    TEST_ASSERT_EQUAL_UINT8(SLOT_A, plan.slot);
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, ota::followUpSlot(plan));
    uint8_t md5A[16];
    md5Of(a, md5A);
    TEST_ASSERT_EQUAL_UINT32(ota::wire(ota::ActivateReason::NoActivationLeft), ask(rx, activateRequest(SLOT_A, md5A)).value);
    TEST_ASSERT_EQUAL(br::After::Stay, rx.after()); // left alone, it waits 30 s with the machine stopped
    TEST_ASSERT_EQUAL(ota::FollowUpStep::Abort, followUpStepFor(rx, false));
    TEST_ASSERT_EQUAL_UINT8(ota::STATUS_OK, ask(rx, ABORT_REQUEST).status);
    TEST_ASSERT_EQUAL(br::After::Reset, rx.after());
    TEST_ASSERT_TRUE(flash.eraseOrder.empty());
    TEST_ASSERT_EQUAL_UINT32(0, flash.programmedWords);
    // The reset starts the trial again: the slot the follow-up watches until it confirms itself.
    SlotState after[SLOT_COUNT] = {stateOf(SLOT_A), stateOf(SLOT_B)};
    const Decision d = decide(after, MODE_IN_BOOTLOADER, 1u << 28);
    TEST_ASSERT_EQUAL(Action::Start, d.action);
    TEST_ASSERT_EQUAL_UINT8(ota::followUpSlot(plan), d.slot);
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_md5_rfc1321_vectors);
    RUN_TEST(test_md5_in_pieces_equals_md5_at_once);
    RUN_TEST(test_sectors_and_slot_ends);
    RUN_TEST(test_free_slot_is_the_one_decide_would_not_start);
    RUN_TEST(test_last_confirmed_slot);
    RUN_TEST(test_begin_refuses_to_erase_the_last_confirmed_slot);
    RUN_TEST(test_install_into_slot_b);
    RUN_TEST(test_install_into_slot_a_erases_each_sector_once_when_first_reached);
    RUN_TEST(test_duplicate_begin_resumes);
    RUN_TEST(test_another_begin_starts_again_and_erases_again);
    RUN_TEST(test_repeated_chunk_is_acknowledged_without_a_second_write);
    RUN_TEST(test_data_longer_than_a_chunk_is_malformed_and_writes_nothing);
    RUN_TEST(test_empty_data_is_malformed_and_writes_nothing);
    RUN_TEST(test_a_chunk_past_the_announced_size_is_refused_and_writes_nothing);
    RUN_TEST(test_a_build_for_the_other_slot_is_refused_before_any_erase);
    RUN_TEST(test_begin_refuses_an_image_that_does_not_fit);
    RUN_TEST(test_end_checks_md5_image_info_slot_and_layout);
    RUN_TEST(test_end_before_the_last_chunk_is_bad_state);
    RUN_TEST(test_erase_and_write_failures_end_the_transfer);
    RUN_TEST(test_a_chunk_that_is_not_whole_words_is_refused_unless_last);
    RUN_TEST(test_data_without_a_transfer_and_unknown_commands);
    RUN_TEST(test_info_from_the_bootloader);
    RUN_TEST(test_info_reports_the_free_slot_invalid_from_its_first_erase);
    RUN_TEST(test_the_boot_that_rejects_a_slot_reports_it_rejected);
    RUN_TEST(test_a_rejection_that_was_not_written_is_not_reported);
    RUN_TEST(test_activate_switches_back_to_a_confirmed_copy);
    RUN_TEST(test_activate_refusals);
    RUN_TEST(test_activate_skips_a_torn_pair);
    RUN_TEST(test_abort_drops_the_transfer_and_leaves);
    RUN_TEST(test_follow_up_abort_ends_the_wait_after_a_refused_activate);
    RUN_TEST(test_follow_up_abort_after_a_cut_transfer_starts_the_old_slot);
    RUN_TEST(test_follow_up_abort_never_undoes_an_install);
    RUN_TEST(test_follow_up_never_aborts_a_bootloader_with_no_valid_slot);
    RUN_TEST(test_fallback_transfer_renews_a_spent_slot);
    RUN_TEST(test_fallback_never_sends_into_the_only_confirmed_build);
    RUN_TEST(test_follow_up_after_a_refused_switch_back_starts_the_trial);
    return UNITY_END();
}
