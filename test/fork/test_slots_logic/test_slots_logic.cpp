// Host tests for the bootloader's slot logic (fork/docs/STM32-PORT.md 13.3 and 13.4): the slot header, the image info block,
// the CRC, decide() and the bootloader's output pin list. The expected numbers for the fixed image come from
// `python fork/scripts/build/gm_slot_header.py --selftest`, so the Python writer of slot.bin and the C++ reader in the bootloader cannot
// drift apart unnoticed.
#include <unity.h>

#include <stdint.h>
#include <string.h>

#include <gm_boot_outputs.h>
#include <gm_slots_logic.cpp> // the code under test, built into this test program
#include <gm_slots_logic.h>

// GaggiuinoV3Outputs.h names its pins with STM32duino's pin names. Here each name is port * 16 + pin, the same encoding as
// gm_boot_outputs::Pin, so the two tables can be compared. A pin added there that is not defined here stops the build.
#define GM_PLATFORM_STM32
#define PA1 (0 * 16 + 1)
#define PA8 (0 * 16 + 8)
#define PA15 (0 * 16 + 15)
#define PC13 (2 * 16 + 13)
#include "../../../lib/GaggiMateController/src/GaggiuinoV3Outputs.h"

using namespace gm_slots;

namespace {

uint8_t g_image[1027];
uint32_t g_header[HEADER_WORDS];
const uint8_t kMd5[16] = {0x43, 0xFA, 0x13, 0xAB, 0x27, 0x83, 0x63, 0x7B, 0x67, 0x0D, 0xFC, 0x8A, 0xB6, 0x83, 0x73, 0xF1};

void fixedImage() {
    for (size_t i = 0; i < 1024; ++i)
        g_image[i] = static_cast<uint8_t>(i & 0xFF);
    g_image[1024] = 1;
    g_image[1025] = 2;
    g_image[1026] = 3;
}

void fixedHeader() {
    fixedImage();
    HeaderFields f{};
    f.seq = 7;
    f.size = sizeof(g_image);
    f.imageCrc = crc32Image(g_image, sizeof(g_image));
    memcpy(f.md5, kMd5, sizeof(kMd5));
    f.slot = SLOT_B;
    f.version = "v1.2.3-test";
    buildHeader(g_header, f);
}

uint32_t mpeg2(const uint8_t *data, size_t length) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < length; ++i) {
        crc ^= static_cast<uint32_t>(data[i]) << 24;
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc & 0x80000000u) ? (crc << 1) ^ 0x04C11DB7u : crc << 1;
    }
    return crc;
}

SlotState confirmed(uint32_t seq) {
    SlotState s;
    s.valid = true;
    s.seq = seq;
    s.confirmed = true;
    return s;
}

SlotState trial(uint32_t seq, uint8_t boots, uint8_t failures) {
    SlotState s;
    s.valid = true;
    s.seq = seq;
    s.bootsUsed = boots;
    s.failures = failures;
    return s;
}

constexpr uint32_t POR = (1u << 27) | (1u << 26) | (1u << 25);
constexpr uint32_t SOFTWARE = (1u << 28) | (1u << 26);
constexpr uint32_t WATCHDOG = (1u << 29) | (1u << 26);

} // namespace

void setUp() {}
void tearDown() {}

// ---- CRC ------------------------------------------------------------------------------------------------------------------
void test_crc_matches_mpeg2_and_the_unit() {
    TEST_ASSERT_EQUAL_HEX32(0x0376E6E7u, mpeg2(reinterpret_cast<const uint8_t *>("123456789"), 9));
    const uint8_t bytes[] = {0x12, 0x34, 0x56, 0x78};
    TEST_ASSERT_EQUAL_HEX32(mpeg2(bytes, 4), crc32Word(0xFFFFFFFFu, 0x12345678u));
    TEST_ASSERT_EQUAL_HEX32(0xDF8A8A2Bu, crc32Word(0xFFFFFFFFu, 0x12345678u)); // the value quoted for the F4's unit
}

void test_crc_of_the_fixed_image_matches_python() {
    fixedImage();
    TEST_ASSERT_EQUAL_HEX32(0x5068B0E4u, crc32Image(g_image, sizeof(g_image)));
}

void test_image_crc_pads_with_erased_bytes() {
    const uint8_t three[] = {1, 2, 3};
    const uint32_t word = 0xFF030201u;
    TEST_ASSERT_EQUAL_HEX32(crc32Words(&word, 1), crc32Image(three, 3));
}

// ---- Header -------------------------------------------------------------------------------------------------------------
void test_header_matches_python() {
    fixedHeader();
    TEST_ASSERT_EQUAL_HEX32(MAGIC, g_header[H_MAGIC]);
    TEST_ASSERT_EQUAL_HEX32(0xAB13FA43u, g_header[H_MD5]);
    TEST_ASSERT_EQUAL_HEX32(0x773629F4u, g_header[H_HEADER_CRC]);
    TEST_ASSERT_EQUAL_UINT32(1027, g_header[H_SIZE]);
    TEST_ASSERT_EQUAL_HEX32(ERASED, g_header[H_CONFIRMED]);
    TEST_ASSERT_EQUAL_HEX32(ERASED, g_header[HEADER_WORDS - 1]);
    TEST_ASSERT_EQUAL_MEMORY("v1.2.3-test", &g_header[H_VERSION], 11);
}

void test_header_checks() {
    fixedHeader();
    TEST_ASSERT_EQUAL(HeaderCheck::Ok, checkHeader(g_header, SLOT_B));
    TEST_ASSERT_EQUAL(HeaderCheck::WrongSlot, checkHeader(g_header, SLOT_A));

    g_header[H_MAGIC] = ERASED;
    TEST_ASSERT_EQUAL(HeaderCheck::NoMagic, checkHeader(g_header, SLOT_B));
    g_header[H_MAGIC] = MAGIC & ~1u; // torn
    TEST_ASSERT_EQUAL(HeaderCheck::NoMagic, checkHeader(g_header, SLOT_B));

    fixedHeader();
    g_header[H_LAYOUT] = 2;
    TEST_ASSERT_EQUAL(HeaderCheck::BadLayout, checkHeader(g_header, SLOT_B));

    fixedHeader();
    g_header[H_SEQ] ^= 1; // half-erased sector: a fixed word changed under an intact magic
    TEST_ASSERT_EQUAL(HeaderCheck::BadHeaderCrc, checkHeader(g_header, SLOT_B));

    fixedHeader();
    g_header[H_VERSION + 15] ^= 0x01000000u; // the last version word is covered too
    TEST_ASSERT_EQUAL(HeaderCheck::BadHeaderCrc, checkHeader(g_header, SLOT_B));

    fixedHeader();
    g_header[H_SIZE] = imageRoom(SLOT_B) + 1;
    g_header[H_HEADER_CRC] = headerCrc(g_header);
    TEST_ASSERT_EQUAL(HeaderCheck::BadSize, checkHeader(g_header, SLOT_B));
    g_header[H_SIZE] = 0;
    g_header[H_HEADER_CRC] = headerCrc(g_header);
    TEST_ASSERT_EQUAL(HeaderCheck::BadSize, checkHeader(g_header, SLOT_B));

    fixedHeader();
    g_header[H_CONFIRMED] = CONFIRM_VALUE; // flag words are outside the header CRC
    g_header[H_BOOTS] = BOOT_CLEAN;
    TEST_ASSERT_EQUAL(HeaderCheck::Ok, checkHeader(g_header, SLOT_B));
}

void test_slot_a_room_is_the_limit() {
    TEST_ASSERT_EQUAL_UINT32(245248, imageRoom(SLOT_A));
    TEST_ASSERT_EQUAL_UINT32(261632, imageRoom(SLOT_B));
    TEST_ASSERT_EQUAL_HEX32(0x08004200u, vectorTableAddress(SLOT_A));
    TEST_ASSERT_EQUAL_HEX32(0x08040200u, vectorTableAddress(SLOT_B));
    TEST_ASSERT_EQUAL_HEX32(0x08003FF0u, BL_INFO_ADDRESS);
    TEST_ASSERT_EQUAL_UINT32(0, vectorTableAddress(SLOT_A) % 512);
    TEST_ASSERT_EQUAL_UINT32(0, vectorTableAddress(SLOT_B) % 512);
}

void test_activation_pairs() {
    fixedHeader();
    TEST_ASSERT_EQUAL_UINT32(7, effectiveSeq(g_header));
    g_header[H_ACTIVATIONS] = 9;
    g_header[H_ACTIVATIONS + 1] = ~9u;
    TEST_ASSERT_EQUAL_UINT32(9, effectiveSeq(g_header));
    g_header[H_ACTIVATIONS + 2] = 12; // torn: the complement never got written
    TEST_ASSERT_EQUAL_UINT32(9, effectiveSeq(g_header));
    g_header[H_ACTIVATIONS + 4] = 13;
    g_header[H_ACTIVATIONS + 5] = ~13u;
    TEST_ASSERT_EQUAL_UINT32(13, effectiveSeq(g_header));
}

void test_slot_state_counts_boots_and_failures() {
    fixedHeader();
    SlotState s = slotState(g_header, true);
    TEST_ASSERT_TRUE(s.valid);
    TEST_ASSERT_FALSE(s.confirmed);
    TEST_ASSERT_FALSE(s.rejected);
    TEST_ASSERT_EQUAL_UINT8(0, s.bootsUsed);

    g_header[H_BOOTS] = BOOT_CLEAN;
    g_header[H_BOOTS + 1] = BOOT_FAILURE;
    g_header[H_BOOTS + 2] = BOOT_BOOTLOADER_WATCHDOG;
    g_header[H_BOOTS + 3] = BOOT_FAILURE & 0xFFFF0000u; // torn: a boot, not a failure
    s = slotState(g_header, true);
    TEST_ASSERT_EQUAL_UINT8(4, s.bootsUsed);
    TEST_ASSERT_EQUAL_UINT8(1, s.failures);

    g_header[H_CONFIRMED] = 0x12345678u; // torn confirm counts
    g_header[H_REJECTED] = 0;            // torn reject counts
    s = slotState(g_header, true);
    TEST_ASSERT_TRUE(s.confirmed);
    TEST_ASSERT_TRUE(s.rejected);

    s = slotState(g_header, false);
    TEST_ASSERT_FALSE(s.valid);
    TEST_ASSERT_FALSE(s.confirmed);
}

void test_vector_table_fits() {
    const uint32_t start = vectorTableAddress(SLOT_A);
    TEST_ASSERT_TRUE(vectorTableFits(SLOT_A, 1000, 0x20020000u, (start + 0x1C4) | 1));
    TEST_ASSERT_FALSE(vectorTableFits(SLOT_A, 1000, 0x20020000u, start + 0x1C4));       // not Thumb
    TEST_ASSERT_FALSE(vectorTableFits(SLOT_A, 1000, 0x20020004u, (start + 0x1C4) | 1)); // stack past SRAM
    TEST_ASSERT_FALSE(vectorTableFits(SLOT_A, 1000, 0x20000000u, (start + 0x1C4) | 1)); // empty stack
    TEST_ASSERT_FALSE(vectorTableFits(SLOT_A, 1000, ERASED, ERASED));                   // erased flash
    TEST_ASSERT_FALSE(vectorTableFits(SLOT_A, 1000, 0x20020000u, (start + 1000) | 1));  // past the image
    TEST_ASSERT_FALSE(vectorTableFits(SLOT_B, 1000, 0x20020000u, (start + 0x1C4) | 1)); // linked for the other slot
    TEST_ASSERT_TRUE(vectorTableFits(SLOT_B, 1000, 0x2001FFF0u, (vectorTableAddress(SLOT_B) + 8) | 1));
}

// ---- Image info block -----------------------------------------------------------------------------------------------------
void test_image_info_is_found_only_aligned_and_whole() {
    uint8_t image[256];
    memset(image, 0xAB, sizeof(image));
    TEST_ASSERT_EQUAL(-1, findImageInfo(image, sizeof(image)));

    ImageInfo info{};
    info.magic = IMAGE_INFO_MAGIC;
    info.magicCheck = ~IMAGE_INFO_MAGIC;
    info.slot = SLOT_A;
    memcpy(image + 72, &info, 8); // not 16 B aligned
    TEST_ASSERT_EQUAL(-1, findImageInfo(image, sizeof(image)));
    memcpy(image + 96, &info, sizeof(info));
    TEST_ASSERT_EQUAL(96, findImageInfo(image, sizeof(image)));
    TEST_ASSERT_EQUAL(-1, findImageInfo(image, 96 + sizeof(info) - 1)); // cut short

    image[100] ^= 1; // check word broken
    TEST_ASSERT_EQUAL(-1, findImageInfo(image, sizeof(image)));
}

// ---- decide(): the table in 13.4 and the cases around it ------------------------------------------------------------------
void test_decide_normal_start_is_the_newest_confirmed() {
    const SlotState s[2] = {confirmed(4), confirmed(3)};
    const Decision d = decide(s, MODE_NONE, POR);
    TEST_ASSERT_EQUAL(Action::Start, d.action);
    TEST_ASSERT_EQUAL_UINT8(SLOT_A, d.slot);
    TEST_ASSERT_EQUAL_UINT8(0, d.writeCount);
}

void test_decide_first_boot_of_a_new_image() {
    const SlotState s[2] = {confirmed(4), trial(5, 0, 0)};
    const Decision d = decide(s, MODE_IN_BOOTLOADER, SOFTWARE); // the bootloader's own reset after the install
    TEST_ASSERT_EQUAL(Action::Start, d.action);
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, d.slot);
    TEST_ASSERT_EQUAL_UINT8(1, d.writeCount);
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, d.writes[0].slot);
    TEST_ASSERT_EQUAL_UINT8(H_BOOTS, d.writes[0].word);
    TEST_ASSERT_EQUAL_UINT32(BOOT_CLEAN, d.writes[0].value);
}

void test_decide_trial_crashed_once() {
    const SlotState s[2] = {confirmed(4), trial(5, 1, 0)};
    const Decision d = decide(s, MODE_NONE, WATCHDOG);
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, d.slot);
    TEST_ASSERT_EQUAL_UINT8(H_BOOTS + 1, d.writes[0].word);
    TEST_ASSERT_EQUAL_UINT32(BOOT_FAILURE, d.writes[0].value);
}

void test_decide_third_crash_reverts() {
    const SlotState s[2] = {confirmed(4), trial(5, 3, 2)};
    const Decision d = decide(s, MODE_NONE, WATCHDOG);
    TEST_ASSERT_EQUAL(Action::Start, d.action);
    TEST_ASSERT_EQUAL_UINT8(SLOT_A, d.slot);
    TEST_ASSERT_EQUAL_UINT8(1, d.writeCount);
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, d.writes[0].slot);
    TEST_ASSERT_EQUAL_UINT8(H_REJECTED, d.writes[0].word);
    TEST_ASSERT_EQUAL_UINT32(REJECT_CRASHED, d.writes[0].value);
}

void test_decide_power_cycles_are_not_failures() {
    const SlotState s[2] = {confirmed(4), trial(5, 3, 2)};
    const Decision d = decide(s, MODE_NONE, POR);
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, d.slot);
    TEST_ASSERT_EQUAL_UINT8(H_BOOTS + 3, d.writes[0].word);
    TEST_ASSERT_EQUAL_UINT32(BOOT_CLEAN, d.writes[0].value);
}

void test_decide_never_confirmed_reverts() {
    const SlotState s[2] = {confirmed(4), trial(5, MAX_BOOTS, 0)};
    const Decision d = decide(s, MODE_NONE, POR);
    TEST_ASSERT_EQUAL_UINT8(SLOT_A, d.slot);
    TEST_ASSERT_EQUAL_UINT8(1, d.writeCount);
    TEST_ASSERT_EQUAL_UINT32(REJECT_NEVER_CONFIRMED, d.writes[0].value);
}

void test_decide_ninth_unconfirmed_boot_still_runs() {
    const SlotState s[2] = {confirmed(4), trial(5, MAX_BOOTS - 1, 0)};
    const Decision d = decide(s, MODE_NONE, POR);
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, d.slot);
    TEST_ASSERT_EQUAL_UINT8(H_BOOTS + MAX_BOOTS - 1, d.writes[0].word);
}

void test_decide_confirmed_trial_runs() {
    const SlotState s[2] = {confirmed(4), confirmed(5)};
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, decide(s, MODE_NONE, WATCHDOG).slot);
}

void test_decide_update_request_waits() {
    const SlotState s[2] = {confirmed(4), confirmed(5)};
    const Decision d = decide(s, MODE_ENTER_UPDATE, SOFTWARE);
    TEST_ASSERT_EQUAL(Action::Wait, d.action);
    TEST_ASSERT_TRUE(d.updateRequested);
    TEST_ASSERT_EQUAL_UINT8(0, d.writeCount);
}

void test_decide_image_cut_short() {
    SlotState s[2] = {confirmed(4), SlotState{}};
    const Decision d = decide(s, MODE_NONE, POR);
    TEST_ASSERT_EQUAL_UINT8(SLOT_A, d.slot);
}

void test_decide_nothing_usable_waits() {
    SlotState rejected = confirmed(9);
    rejected.rejected = true;
    const SlotState s[2] = {SlotState{}, rejected};
    const Decision d = decide(s, MODE_NONE, POR);
    TEST_ASSERT_EQUAL(Action::Wait, d.action);
    TEST_ASSERT_FALSE(d.updateRequested);
    TEST_ASSERT_EQUAL_UINT8(NO_SLOT, d.slot);
}

void test_decide_activation_makes_the_older_slot_newest() {
    const SlotState s[2] = {confirmed(6), confirmed(5)}; // A: install 4, activation pair 6
    TEST_ASSERT_EQUAL_UINT8(SLOT_A, decide(s, MODE_NONE, POR).slot);
}

void test_decide_tie_takes_slot_a() {
    const SlotState s[2] = {confirmed(1), confirmed(1)}; // both flashed over the ST-Link as sequence 1
    TEST_ASSERT_EQUAL_UINT8(SLOT_A, decide(s, MODE_NONE, POR).slot);
}

void test_decide_watchdog_in_the_bootloader_is_not_a_failure() {
    const SlotState s[2] = {confirmed(4), trial(5, 2, 2)};
    const Decision d = decide(s, MODE_IN_BOOTLOADER, WATCHDOG);
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, d.slot);
    TEST_ASSERT_EQUAL_UINT32(BOOT_BOOTLOADER_WATCHDOG, d.writes[0].value);
}

void test_decide_watchdog_before_the_first_start_is_not_a_failure() {
    const SlotState s[2] = {confirmed(4), trial(5, 0, 0)};
    const Decision d = decide(s, MODE_NONE, WATCHDOG);
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, d.slot);
    TEST_ASSERT_EQUAL_UINT32(BOOT_CLEAN, d.writes[0].value);
}

void test_decide_falls_back_to_an_older_trial_with_a_clean_cause() {
    // Both unconfirmed: B (newest) fails a third time; A, which was not running, starts with a clean boot word.
    const SlotState s[2] = {trial(4, 1, 0), trial(5, 3, 2)};
    const Decision d = decide(s, MODE_NONE, WATCHDOG);
    TEST_ASSERT_EQUAL_UINT8(SLOT_A, d.slot);
    TEST_ASSERT_EQUAL_UINT8(2, d.writeCount);
    TEST_ASSERT_EQUAL_UINT8(SLOT_B, d.writes[0].slot);
    TEST_ASSERT_EQUAL_UINT32(REJECT_CRASHED, d.writes[0].value);
    TEST_ASSERT_EQUAL_UINT8(SLOT_A, d.writes[1].slot);
    TEST_ASSERT_EQUAL_UINT8(H_BOOTS + 1, d.writes[1].word);
    TEST_ASSERT_EQUAL_UINT32(BOOT_CLEAN, d.writes[1].value);
}

void test_decide_both_trials_used_up_waits() {
    const SlotState s[2] = {trial(4, MAX_BOOTS, 0), trial(5, MAX_BOOTS, 0)};
    const Decision d = decide(s, MODE_NONE, POR);
    TEST_ASSERT_EQUAL(Action::Wait, d.action);
    TEST_ASSERT_EQUAL_UINT8(2, d.writeCount);
}

void test_reset_cause() {
    TEST_ASSERT_EQUAL_UINT32(BOOT_CLEAN, resetCause(POR, MODE_NONE));
    TEST_ASSERT_EQUAL_UINT32(BOOT_CLEAN, resetCause(SOFTWARE, MODE_IN_BOOTLOADER));
    TEST_ASSERT_EQUAL_UINT32(BOOT_FAILURE, resetCause(WATCHDOG, MODE_NONE));
    TEST_ASSERT_EQUAL_UINT32(BOOT_FAILURE, resetCause(WATCHDOG | POR, MODE_NONE)); // the bootloader clears the flags each boot
    TEST_ASSERT_EQUAL_UINT32(BOOT_BOOTLOADER_WATCHDOG, resetCause(WATCHDOG, MODE_IN_BOOTLOADER));
}

// ---- The bootloader's output pins ----------------------------------------------------------------------------------------
void test_boot_outputs_match_the_controller() {
    const size_t count = sizeof(GAGGIUINO_V3_OUTPUTS) / sizeof(GAGGIUINO_V3_OUTPUTS[0]);
    TEST_ASSERT_EQUAL(count, gm_boot_outputs::COUNT);
    for (size_t i = 0; i < count; ++i) {
        bool found = false;
        for (const gm_boot_outputs::Pin &p : gm_boot_outputs::PINS)
            if (p.port * 16 + p.pin == GAGGIUINO_V3_OUTPUTS[i].pin && p.onLevel == GAGGIUINO_V3_OUTPUTS[i].onLevel)
                found = true;
        TEST_ASSERT_TRUE_MESSAGE(found, "a controller output is missing from gm_boot_outputs.h");
    }
}

void test_boot_output_masks() {
    using namespace gm_boot_outputs;
    TEST_ASSERT_EQUAL_HEX16((1u << 15) | (1u << 8) | (1u << 1), mask(PORT_A));
    TEST_ASSERT_EQUAL_HEX16(1u << 13, mask(PORT_C));
    TEST_ASSERT_EQUAL_HEX16(0, offHighMask(PORT_A));
    TEST_ASSERT_EQUAL_HEX32(0xC003000Cu, twoBitMask(mask(PORT_A)));
    TEST_ASSERT_EQUAL_HEX32(0x40010004u, outputMode(mask(PORT_A)));
    TEST_ASSERT_EQUAL_HEX32(0x04000000u, outputMode(mask(PORT_C)));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_crc_matches_mpeg2_and_the_unit);
    RUN_TEST(test_crc_of_the_fixed_image_matches_python);
    RUN_TEST(test_image_crc_pads_with_erased_bytes);
    RUN_TEST(test_header_matches_python);
    RUN_TEST(test_header_checks);
    RUN_TEST(test_slot_a_room_is_the_limit);
    RUN_TEST(test_activation_pairs);
    RUN_TEST(test_slot_state_counts_boots_and_failures);
    RUN_TEST(test_vector_table_fits);
    RUN_TEST(test_image_info_is_found_only_aligned_and_whole);
    RUN_TEST(test_decide_normal_start_is_the_newest_confirmed);
    RUN_TEST(test_decide_first_boot_of_a_new_image);
    RUN_TEST(test_decide_trial_crashed_once);
    RUN_TEST(test_decide_third_crash_reverts);
    RUN_TEST(test_decide_power_cycles_are_not_failures);
    RUN_TEST(test_decide_never_confirmed_reverts);
    RUN_TEST(test_decide_ninth_unconfirmed_boot_still_runs);
    RUN_TEST(test_decide_confirmed_trial_runs);
    RUN_TEST(test_decide_update_request_waits);
    RUN_TEST(test_decide_image_cut_short);
    RUN_TEST(test_decide_nothing_usable_waits);
    RUN_TEST(test_decide_activation_makes_the_older_slot_newest);
    RUN_TEST(test_decide_tie_takes_slot_a);
    RUN_TEST(test_decide_watchdog_in_the_bootloader_is_not_a_failure);
    RUN_TEST(test_decide_watchdog_before_the_first_start_is_not_a_failure);
    RUN_TEST(test_decide_falls_back_to_an_older_trial_with_a_clean_cause);
    RUN_TEST(test_decide_both_trials_used_up_waits);
    RUN_TEST(test_reset_cause);
    RUN_TEST(test_boot_outputs_match_the_controller);
    RUN_TEST(test_boot_output_masks);
    return UNITY_END();
}
