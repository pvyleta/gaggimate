// Pins the requests the fork adds to the UART update protocol (fork/lib/gm_j1/src/UartOtaSlots.h): the INFO answer's
// bytes, what the application does with each request, the module's choice at start, the follow-up after an install and the
// module's answer to a refusal (firmware-update.md 8). The INFO layout is part of the frozen path (section 10), so
// the byte offsets are pinned here. The counts in the rejection note (RejectionNote.h), the follow-up's step and the fallback
// transfer are checked against the bootloader's own decide() and lastConfirmed() (gm_slots_logic.h).
#include <unity.h>

#include <string.h>
#include <string>

#include <RejectionNote.h>
#include <UartOtaRefusal.h>
#include <UartOtaSlots.cpp>
#include <gm_slots_logic.cpp> // the code under test, built into this test program
#include <gm_slots_ota.h>

using namespace gm_uart_ota;

void setUp() {}
void tearDown() {}

namespace {

void fillMd5(uint8_t md5[MD5_LEN], uint8_t seed) {
    for (size_t i = 0; i < MD5_LEN; ++i)
        md5[i] = static_cast<uint8_t>(seed + 7 * i);
}

SlotInfo slot(bool valid, bool confirmed, bool rejected, uint32_t seq, uint8_t md5Seed) {
    SlotInfo s;
    s.valid = valid;
    s.confirmed = confirmed;
    s.rejected = rejected;
    s.seq = seq;
    fillMd5(s.md5, md5Seed);
    return s;
}

InfoAnswer sample() {
    InfoAnswer a;
    a.who = WHO_APPLICATION;
    a.running = 0;
    a.free = 1;
    a.bootloaderVersion = 2;
    a.slots[0] = slot(true, true, false, 4, 0x10);
    a.slots[0].size = 160180;
    a.slots[0].bootsUsed = 1;
    strcpy(a.slots[0].version, "v0.0.0-g6d90292");
    a.slots[1] = slot(true, false, true, 5, 0x20);
    a.slots[1].rejectReason = 1;
    a.slots[1].bootsUsed = 3;
    a.slots[1].failures = 3;
    a.slots[1].size = 160200;
    strcpy(a.slots[1].version, "v0.0.0-gabcdef0-dirty");
    return a;
}

} // namespace

// ---- INFO ------------------------------------------------------------------------------------------------------------------
void test_info_answer_bytes_are_pinned() {
    uint8_t out[INFO_RESPONSE_LEN + 4];
    memset(out, 0xEE, sizeof(out));
    TEST_ASSERT_EQUAL_UINT32(198, encodeInfo(sample(), out, sizeof(out)));
    // The usual 6 B response first: a sender that reads only those is not confused.
    const uint8_t head[] = {0x85, 0x00, 0x01, 0x00, 0x00, 0x00, WHO_APPLICATION, 0, 1, 0, 2, 0, 0, 0};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(head, out, sizeof(head));
    // Slot A at 14: flags valid|confirmed, reason 0, 1 boot, 0 failures, seq 4, size 160180, md5, version.
    TEST_ASSERT_EQUAL_HEX8(0x03, out[14]);
    TEST_ASSERT_EQUAL_UINT8(0, out[15]);
    TEST_ASSERT_EQUAL_UINT8(1, out[16]);
    TEST_ASSERT_EQUAL_UINT8(0, out[17]);
    TEST_ASSERT_EQUAL_UINT32(4, getU32(out + 18));
    TEST_ASSERT_EQUAL_UINT32(160180, getU32(out + 22));
    TEST_ASSERT_EQUAL_HEX8(0x10, out[26]);
    TEST_ASSERT_EQUAL_HEX8(0x10 + 7 * 15, out[41]);
    TEST_ASSERT_EQUAL_STRING("v0.0.0-g6d90292", reinterpret_cast<const char *>(out + 42));
    TEST_ASSERT_EQUAL_UINT8(0, out[42 + 63]);
    // Slot B at 106: valid|rejected, reason 1 (crashed), 3 boots, 3 failures.
    TEST_ASSERT_EQUAL_HEX8(0x05, out[106]);
    TEST_ASSERT_EQUAL_UINT8(1, out[107]);
    TEST_ASSERT_EQUAL_UINT8(3, out[108]);
    TEST_ASSERT_EQUAL_UINT8(3, out[109]);
    TEST_ASSERT_EQUAL_UINT32(5, getU32(out + 110));
    TEST_ASSERT_EQUAL_STRING("v0.0.0-gabcdef0-dirty", reinterpret_cast<const char *>(out + 134));
    TEST_ASSERT_EQUAL_HEX8(0xEE, out[198]); // nothing written past the answer
}

void test_info_round_trip() {
    uint8_t out[INFO_RESPONSE_LEN];
    encodeInfo(sample(), out, sizeof(out));
    InfoAnswer back;
    TEST_ASSERT_TRUE(decodeInfo(out, sizeof(out), back));
    const InfoAnswer a = sample();
    TEST_ASSERT_EQUAL_UINT8(a.who, back.who);
    TEST_ASSERT_EQUAL_UINT8(a.running, back.running);
    TEST_ASSERT_EQUAL_UINT8(a.free, back.free);
    TEST_ASSERT_EQUAL_UINT32(2, back.bootloaderVersion);
    for (int s = 0; s < 2; ++s) {
        TEST_ASSERT_EQUAL(a.slots[s].valid, back.slots[s].valid);
        TEST_ASSERT_EQUAL(a.slots[s].confirmed, back.slots[s].confirmed);
        TEST_ASSERT_EQUAL(a.slots[s].rejected, back.slots[s].rejected);
        TEST_ASSERT_EQUAL_UINT8(a.slots[s].rejectReason, back.slots[s].rejectReason);
        TEST_ASSERT_EQUAL_UINT8(a.slots[s].bootsUsed, back.slots[s].bootsUsed);
        TEST_ASSERT_EQUAL_UINT8(a.slots[s].failures, back.slots[s].failures);
        TEST_ASSERT_EQUAL_UINT32(a.slots[s].seq, back.slots[s].seq);
        TEST_ASSERT_EQUAL_UINT32(a.slots[s].size, back.slots[s].size);
        TEST_ASSERT_EQUAL_HEX8_ARRAY(a.slots[s].md5, back.slots[s].md5, MD5_LEN);
        TEST_ASSERT_EQUAL_STRING(a.slots[s].version, back.slots[s].version);
    }
}

void test_info_version_is_nul_padded_and_terminated() {
    InfoAnswer a = sample();
    memset(a.slots[0].version, 'x', sizeof(a.slots[0].version)); // garbage after the string must not reach the wire
    strcpy(a.slots[0].version, "v1");
    for (size_t i = 0; i < VERSION_LEN; ++i)
        a.slots[1].version[i] = static_cast<char>('a' + i % 26); // all 64 bytes used, no NUL
    a.slots[1].version[VERSION_LEN] = '\0';
    uint8_t out[INFO_RESPONSE_LEN];
    encodeInfo(a, out, sizeof(out));
    for (size_t i = 2; i < VERSION_LEN; ++i)
        TEST_ASSERT_EQUAL_UINT8(0, out[42 + i]);
    InfoAnswer back;
    TEST_ASSERT_TRUE(decodeInfo(out, sizeof(out), back));
    TEST_ASSERT_EQUAL_STRING("v1", back.slots[0].version);
    TEST_ASSERT_EQUAL_UINT32(VERSION_LEN, strlen(back.slots[1].version));
}

void test_info_decode_refuses_what_is_not_an_answer() {
    uint8_t out[INFO_RESPONSE_LEN + 20];
    InfoAnswer back;
    encodeInfo(sample(), out, sizeof(out));
    TEST_ASSERT_FALSE(decodeInfo(out, INFO_RESPONSE_LEN - 1, back));
    TEST_ASSERT_FALSE(decodeInfo(nullptr, INFO_RESPONSE_LEN, back));
    TEST_ASSERT_TRUE(decodeInfo(out, sizeof(out), back)); // a later layout appends fields
    out[0] = CMD_BEGIN | RESPONSE_FLAG;
    TEST_ASSERT_FALSE(decodeInfo(out, INFO_RESPONSE_LEN, back));
    encodeInfo(sample(), out, sizeof(out));
    out[1] = STATUS_BAD_STATE;
    TEST_ASSERT_FALSE(decodeInfo(out, INFO_RESPONSE_LEN, back));
    encodeInfo(sample(), out, sizeof(out));
    putU32(out + 2, 0);
    TEST_ASSERT_FALSE(decodeInfo(out, INFO_RESPONSE_LEN, back));
    encodeInfo(sample(), out, sizeof(out));
    out[8] = 2; // free slot
    TEST_ASSERT_FALSE(decodeInfo(out, INFO_RESPONSE_LEN, back));
    encodeInfo(sample(), out, sizeof(out));
    out[7] = 5; // running slot
    TEST_ASSERT_FALSE(decodeInfo(out, INFO_RESPONSE_LEN, back));
    out[7] = SLOT_NONE;
    TEST_ASSERT_TRUE(decodeInfo(out, INFO_RESPONSE_LEN, back));
    out[6] = 7; // who
    TEST_ASSERT_FALSE(decodeInfo(out, INFO_RESPONSE_LEN, back));
    TEST_ASSERT_EQUAL_UINT32(0, encodeInfo(sample(), out, INFO_RESPONSE_LEN - 1));
}

void test_activate_request_bytes() {
    uint8_t md5[MD5_LEN];
    fillMd5(md5, 0x30);
    uint8_t out[ACTIVATE_LEN];
    TEST_ASSERT_EQUAL_UINT32(18, encodeActivate(1, md5, out));
    TEST_ASSERT_EQUAL_HEX8(0x06, out[0]);
    TEST_ASSERT_EQUAL_UINT8(1, out[1]);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(md5, out + 2, MD5_LEN);
}

// ---- The application's answers --------------------------------------------------------------------------------------------
static AppAction act(const uint8_t *request, size_t length, uint8_t out[RESPONSE_LEN]) {
    memset(out, 0xEE, RESPONSE_LEN);
    return appAction(request, length, out);
}

void test_app_info_begin_and_activate() {
    uint8_t out[RESPONSE_LEN];
    const uint8_t info[] = {CMD_INFO};
    TEST_ASSERT_EQUAL(AppAction::Info, act(info, 1, out));
    uint8_t begin[BEGIN_LEN] = {CMD_BEGIN};
    TEST_ASSERT_EQUAL(AppAction::EnterBootloader, act(begin, sizeof(begin), out));
    uint8_t activate[ACTIVATE_LEN] = {CMD_ACTIVATE, 1};
    TEST_ASSERT_EQUAL(AppAction::EnterBootloader, act(activate, sizeof(activate), out));
    for (uint8_t byte : out)
        TEST_ASSERT_EQUAL_HEX8(0xEE, byte); // no answer: the bootloader answers the retransmit
}

void test_app_refuses_malformed_begin_and_activate() {
    uint8_t out[RESPONSE_LEN];
    uint8_t begin[BEGIN_LEN] = {CMD_BEGIN};
    TEST_ASSERT_EQUAL(AppAction::Answer, act(begin, BEGIN_LEN - 1, out));
    const uint8_t malformedBegin[] = {0x81, STATUS_MALFORMED, 0, 0, 0, 0};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(malformedBegin, out, RESPONSE_LEN);
    uint8_t activate[ACTIVATE_LEN] = {CMD_ACTIVATE, 2};
    TEST_ASSERT_EQUAL(AppAction::Answer, act(activate, sizeof(activate), out));
    const uint8_t malformedActivate[] = {0x86, STATUS_MALFORMED, 0, 0, 0, 0};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(malformedActivate, out, RESPONSE_LEN);
    activate[1] = 0;
    TEST_ASSERT_EQUAL(AppAction::Answer, act(activate, ACTIVATE_LEN - 1, out));
}

void test_app_answers_data_end_abort_as_the_refusal_did() {
    // No transfer runs in the application, so DATA, END and ABORT get what controller-stm32-blackpill answers.
    const uint8_t commands[] = {CMD_DATA, CMD_END, CMD_ABORT};
    for (uint8_t cmd : commands) {
        uint8_t request[DATA_HEADER_LEN + 4] = {cmd};
        uint8_t out[RESPONSE_LEN];
        uint8_t refusal[RESPONSE_LEN];
        TEST_ASSERT_EQUAL(AppAction::Answer, act(request, sizeof(request), out));
        TEST_ASSERT_EQUAL_UINT32(RESPONSE_LEN, refusalResponse(request, sizeof(request), refusal));
        TEST_ASSERT_EQUAL_HEX8_ARRAY(refusal, out, RESPONSE_LEN);
    }
}

void test_app_ignores_unknown_empty_and_oversized() {
    uint8_t out[RESPONSE_LEN];
    const uint8_t unknown[] = {0x07};
    TEST_ASSERT_EQUAL(AppAction::Ignore, act(unknown, 1, out));
    TEST_ASSERT_EQUAL(AppAction::Ignore, act(unknown, 0, out));
    TEST_ASSERT_EQUAL(AppAction::Ignore, act(nullptr, 1, out));
    static uint8_t big[DATA_HEADER_LEN + CHUNK_SIZE + 1] = {CMD_INFO};
    TEST_ASSERT_EQUAL(AppAction::Ignore, act(big, sizeof(big), out));
}

void test_busy_answer_bytes() {
    uint8_t out[RESPONSE_LEN];
    busyAnswer(CMD_BEGIN, out);
    const uint8_t expected[] = {0x81, STATUS_BAD_STATE, 0x01, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, out, RESPONSE_LEN);
    busyAnswer(CMD_ACTIVATE, out);
    TEST_ASSERT_EQUAL_HEX8(0x86, out[0]);
}

// ---- The module's plan (8.1) ----------------------------------------------------------------------------------------------
namespace {
uint8_t g_bundle[SLOT_COUNT][MD5_LEN];

void bundle() {
    fillMd5(g_bundle[0], 0xA0); // the module's build for slot A
    fillMd5(g_bundle[1], 0xB0); // ... for slot B
}

InfoAnswer app(uint8_t running) {
    InfoAnswer a;
    a.who = WHO_APPLICATION;
    a.running = running;
    a.free = static_cast<uint8_t>(1 - running);
    return a;
}
} // namespace

void test_plan_up_to_date_when_the_running_slot_holds_the_build() {
    bundle();
    InfoAnswer a = app(0);
    a.slots[0] = slot(true, false, false, 1, 0xA0); // on trial still counts: it runs
    const Plan plan = planUpdate(a, g_bundle);
    TEST_ASSERT_EQUAL(PlanKind::UpToDate, plan.kind);
    TEST_ASSERT_EQUAL_UINT8(0, plan.slot);
}

void test_plan_send_to_the_free_slot() {
    bundle();
    InfoAnswer a = app(0);
    a.slots[0] = slot(true, true, false, 4, 0x11); // an older build runs
    Plan plan = planUpdate(a, g_bundle);
    TEST_ASSERT_EQUAL(PlanKind::Send, plan.kind);
    TEST_ASSERT_EQUAL_UINT8(1, plan.slot);
    a.slots[1] = slot(true, true, false, 3, 0x22); // another build in the free slot
    plan = planUpdate(a, g_bundle);
    TEST_ASSERT_EQUAL(PlanKind::Send, plan.kind);
    a.slots[1] = slot(true, false, false, 5, 0xB0); // the module's build, valid but never confirmed: sent again
    plan = planUpdate(a, g_bundle);
    TEST_ASSERT_EQUAL(PlanKind::Send, plan.kind);
    a.slots[1] = slot(false, false, false, 0, 0xB0); // the same MD5 in an invalid slot means nothing
    a.slots[1].valid = false;
    plan = planUpdate(a, g_bundle);
    TEST_ASSERT_EQUAL(PlanKind::Send, plan.kind);
}

void test_plan_activate_a_confirmed_copy() {
    bundle();
    InfoAnswer a = app(1); // B runs a newer build; the module went back to an older release
    a.slots[1] = slot(true, true, false, 5, 0x33);
    a.slots[0] = slot(true, true, false, 4, 0xA0);
    const Plan plan = planUpdate(a, g_bundle);
    TEST_ASSERT_EQUAL(PlanKind::Activate, plan.kind);
    TEST_ASSERT_EQUAL_UINT8(0, plan.slot);
}

void test_plan_never_resends_a_rejected_image() {
    bundle();
    InfoAnswer a = app(0);
    a.slots[0] = slot(true, true, false, 4, 0x11);
    a.slots[1] = slot(true, false, true, 5, 0xB0);
    const Plan plan = planUpdate(a, g_bundle);
    TEST_ASSERT_EQUAL(PlanKind::Rejected, plan.kind);
    TEST_ASSERT_EQUAL_UINT8(1, plan.slot);
}

void test_plan_from_the_bootloader() {
    bundle();
    InfoAnswer a;
    a.who = WHO_BOOTLOADER;
    a.running = SLOT_NONE;
    a.free = 0; // no slot can start
    Plan plan = planUpdate(a, g_bundle);
    TEST_ASSERT_EQUAL(PlanKind::Send, plan.kind);
    TEST_ASSERT_EQUAL_UINT8(0, plan.slot);
    // A transfer to B was cut; A still holds an older build and would start.
    a.free = 1;
    a.slots[0] = slot(true, true, false, 4, 0x11);
    plan = planUpdate(a, g_bundle);
    TEST_ASSERT_EQUAL(PlanKind::Send, plan.kind);
    TEST_ASSERT_EQUAL_UINT8(1, plan.slot);
    // The slot the bootloader would start already holds the module's build: nothing to do, it starts it after 30 s.
    a.slots[0] = slot(true, false, false, 6, 0xA0);
    plan = planUpdate(a, g_bundle);
    TEST_ASSERT_EQUAL(PlanKind::UpToDate, plan.kind);
    TEST_ASSERT_EQUAL_UINT8(0, plan.slot);
}

void test_plan_uses_the_build_for_each_slot() {
    bundle();
    InfoAnswer a = app(0);
    a.slots[0] = slot(true, true, false, 4, 0xB0); // slot A holding the MD5 of the B build cannot be up to date
    const Plan plan = planUpdate(a, g_bundle);
    TEST_ASSERT_EQUAL(PlanKind::Send, plan.kind);
    TEST_ASSERT_EQUAL_UINT8(1, plan.slot);
}

void test_plan_reverts_before_erasing_the_last_confirmed_build() {
    bundle();
    InfoAnswer a = app(1);
    a.slots[1] = slot(true, false, false, 5, 0x33); // B runs another build on trial
    a.slots[0] = slot(true, true, false, 4, 0x11);  // A holds an older build, the only confirmed one
    Plan plan = planUpdate(a, g_bundle);
    TEST_ASSERT_EQUAL(PlanKind::Revert, plan.kind);
    TEST_ASSERT_EQUAL_UINT8(0, plan.slot);
    // The same from a bootloader that waits for the module while B is the newest.
    a.who = WHO_BOOTLOADER;
    a.running = SLOT_NONE;
    plan = planUpdate(a, g_bundle);
    TEST_ASSERT_EQUAL(PlanKind::Revert, plan.kind);
    TEST_ASSERT_EQUAL_UINT8(0, plan.slot);
    // After the switch A runs, confirmed: B, the old trial, is free and the module's build goes there.
    a = app(0);
    a.slots[0] = slot(true, true, false, 6, 0x11);
    a.slots[1] = slot(true, false, false, 5, 0x33);
    plan = planUpdate(a, g_bundle);
    TEST_ASSERT_EQUAL(PlanKind::Send, plan.kind);
    TEST_ASSERT_EQUAL_UINT8(1, plan.slot);
}

void test_plan_sends_when_something_confirmed_stays() {
    bundle();
    InfoAnswer a = app(1);
    a.slots[1] = slot(true, true, false, 5, 0x33); // B confirmed: A may be written over
    a.slots[0] = slot(true, true, false, 4, 0x11);
    TEST_ASSERT_EQUAL(PlanKind::Send, planUpdate(a, g_bundle).kind);
    a.slots[1].confirmed = false;
    a.slots[0].rejected = true; // nothing to fall back to in A anyway
    TEST_ASSERT_EQUAL(PlanKind::Send, planUpdate(a, g_bundle).kind);
    a.slots[0] = slot(false, false, false, 0, 0x11); // A empty
    a.slots[0].valid = false;
    TEST_ASSERT_EQUAL(PlanKind::Send, planUpdate(a, g_bundle).kind);
}

// The module's Revert and the bootloader's refusal of BEGIN (gm_slots::lastConfirmed()) agree on every combination of slot
// states, read from the INFO answer of the bootloader itself (its free slot is freeSlotFor()).
void test_plan_reverts_exactly_when_the_bootloader_would_refuse() {
    bundle();
    namespace gs = gm_slots;
    int reverts = 0;
    for (unsigned bits = 0; bits < 64; ++bits) {
        gs::SlotState states[gs::SLOT_COUNT];
        for (uint8_t s = 0; s < gs::SLOT_COUNT; ++s) {
            const unsigned b = bits >> (3 * s);
            states[s].valid = (b & 1) != 0;
            states[s].confirmed = states[s].valid && (b & 2) != 0;
            states[s].rejected = states[s].valid && (b & 4) != 0;
            states[s].seq = states[s].valid ? 4u + s : 0u;
        }
        for (int newerA = 0; newerA < 2; ++newerA) {
            if (newerA && states[gs::SLOT_A].valid)
                states[gs::SLOT_A].seq = 9;
            InfoAnswer a;
            a.who = WHO_BOOTLOADER;
            a.running = SLOT_NONE;
            a.free = gs::freeSlotFor(states);
            for (uint8_t s = 0; s < gs::SLOT_COUNT; ++s)
                a.slots[s] = slot(states[s].valid, states[s].confirmed, states[s].rejected, states[s].seq, 0x40 + s);
            const bool refused = gs::lastConfirmed(states, a.free);
            const PlanKind kind = planUpdate(a, g_bundle).kind;
            TEST_ASSERT_EQUAL_MESSAGE(refused, kind == PlanKind::Revert, "plan and bootloader disagree");
            reverts += refused ? 1 : 0;
        }
    }
    TEST_ASSERT_TRUE(reverts > 0);
}

// ---- The follow-up after an install ----------------------------------------------------------------------------------------
namespace {
InfoAnswer bootloaderWaits(const SlotInfo &a, const SlotInfo &b) {
    InfoAnswer info;
    info.who = WHO_BOOTLOADER;
    info.running = SLOT_NONE;
    info.free = 1;
    info.slots[0] = a;
    info.slots[1] = b;
    return info;
}

SlotInfo invalidSlot() { return SlotInfo{}; }
} // namespace

void test_follow_up_asks_an_application_again() {
    InfoAnswer a = app(1);
    a.slots[0] = slot(true, true, false, 4, 0x11);
    a.slots[1] = slot(true, false, false, 5, 0xB0);
    TEST_ASSERT_EQUAL(FollowUpStep::Ask, followUpStep(a, false));
    TEST_ASSERT_EQUAL(FollowUpStep::Ask, followUpStep(a, true));
    a.slots[0] = invalidSlot(); // whatever the slots hold: only a bootloader is kept waiting by INFO
    a.slots[1].rejected = true;
    TEST_ASSERT_EQUAL(FollowUpStep::Ask, followUpStep(a, false));
}

void test_follow_up_aborts_a_bootloader_that_holds_a_slot_to_start() {
    // A refused ACTIVATE: both slots valid, the bootloader waits for the module's next request.
    InfoAnswer a = bootloaderWaits(slot(true, true, false, 4, 0xA0), slot(true, true, false, 5, 0x33));
    TEST_ASSERT_EQUAL(FollowUpStep::Abort, followUpStep(a, false));
    // A transfer to B that failed: B is invalid from its first erase on, A starts.
    a = bootloaderWaits(slot(true, true, false, 4, 0x11), invalidSlot());
    TEST_ASSERT_EQUAL(FollowUpStep::Abort, followUpStep(a, false));
    // A trial counts: the bootloader starts it again.
    a = bootloaderWaits(invalidSlot(), slot(true, false, false, 5, 0xB0));
    TEST_ASSERT_EQUAL(FollowUpStep::Abort, followUpStep(a, false));
    // One ABORT per follow-up: a bootloader that answered it has reset, so if it still waits it has nothing to start, and
    // asking less often lets a give-up run if the ABORT did not reach it.
    TEST_ASSERT_EQUAL(FollowUpStep::Pause, followUpStep(a, true));
}

void test_follow_up_leaves_a_bootloader_with_nothing_to_start_alone() {
    // An ABORT would only reset it into the same wait; INFO pauses instead.
    InfoAnswer a = bootloaderWaits(invalidSlot(), invalidSlot());
    TEST_ASSERT_EQUAL(FollowUpStep::Pause, followUpStep(a, false));
    a = bootloaderWaits(slot(true, true, true, 4, 0x11), slot(true, false, true, 5, 0xB0)); // both rejected
    TEST_ASSERT_EQUAL(FollowUpStep::Pause, followUpStep(a, false));
    a = bootloaderWaits(slot(true, true, true, 4, 0x11), invalidSlot());
    TEST_ASSERT_EQUAL(FollowUpStep::Pause, followUpStep(a, false));
}

// The follow-up aborts every wait that the bootloader can end by starting a slot, read from the bootloader's own INFO answer
// and checked against its own decide() at the reset that the ABORT causes. The two may differ only where decide() rejects a
// trial that has used its boots at that reset: then the ABORT costs one more reset into the same wait.
void test_follow_up_aborts_whenever_the_bootloader_would_start_a_slot() {
    namespace gs = gm_slots;
    uint32_t header[gs::HEADER_WORDS];
    for (uint32_t &word : header)
        word = gs::ERASED;
    int aborts = 0;
    int extraResets = 0;
    for (unsigned bits = 0; bits < (1u << 8); ++bits) {
        gs::SlotState states[gs::SLOT_COUNT];
        for (uint8_t s = 0; s < gs::SLOT_COUNT; ++s) {
            const unsigned b = bits >> (4 * s);
            states[s].valid = (b & 1) != 0;
            states[s].confirmed = states[s].valid && (b & 2) != 0;
            states[s].rejected = states[s].valid && (b & 4) != 0;
            states[s].bootsUsed = states[s].valid && (b & 8) != 0 ? gs::MAX_BOOTS : 0;
            states[s].seq = states[s].valid ? 4u + s : 0u;
        }
        InfoAnswer info;
        info.who = WHO_BOOTLOADER;
        info.running = SLOT_NONE;
        info.free = gs::freeSlotFor(states);
        for (uint8_t s = 0; s < gs::SLOT_COUNT; ++s)
            info.slots[s] = gs::slotInfo(header, states[s]);
        const bool starts = gs::decide(states, gs::MODE_IN_BOOTLOADER, 1u << 28).action == gs::Action::Start;
        const FollowUpStep step = followUpStep(info, false);
        if (starts)
            TEST_ASSERT_EQUAL_MESSAGE(FollowUpStep::Abort, step, "a bootloader that could start a slot is not aborted");
        uint8_t order[gs::SLOT_COUNT];
        TEST_ASSERT_EQUAL_MESSAGE(gs::candidates(states, order) > 0, step == FollowUpStep::Abort, "abort without a candidate");
        aborts += step == FollowUpStep::Abort ? 1 : 0;
        extraResets += step == FollowUpStep::Abort && !starts ? 1 : 0;
        TEST_ASSERT_EQUAL(FollowUpStep::Pause, followUpStep(info, true));
    }
    TEST_ASSERT_TRUE(aborts > 0);
    TEST_ASSERT_TRUE(extraResets > 0); // the trial at its limit is in the table
}

// A module that starts while the bootloader waits with no valid slot sends the slot A build at once (8.1 and 9). The
// follow-up's rule is not the start check's: there the waiting bootloader is what the transfer needs, and nothing is aborted.
void test_start_check_still_sends_to_a_bootloader_with_no_valid_slot() {
    bundle();
    InfoAnswer a = bootloaderWaits(invalidSlot(), invalidSlot());
    a.free = 0; // freeSlotFor() with no candidate
    const Plan plan = planUpdate(a, g_bundle);
    TEST_ASSERT_EQUAL(PlanKind::Send, plan.kind);
    TEST_ASSERT_EQUAL_UINT8(0, plan.slot);
    TEST_ASSERT_NOT_EQUAL(FollowUpStep::Abort, followUpStep(a, false)); // and the follow-up never aborts it either
}

// ---- The follow-up after a switch back (T-79) ------------------------------------------------------------------------------
void test_follow_up_slot() {
    Plan plan;
    for (uint8_t s = 0; s < SLOT_COUNT; ++s) {
        plan.slot = s;
        plan.kind = PlanKind::Send; // the slot written
        TEST_ASSERT_EQUAL_UINT8(s, followUpSlot(plan));
        plan.kind = PlanKind::Activate; // the slot activated
        TEST_ASSERT_EQUAL_UINT8(s, followUpSlot(plan));
        plan.kind = PlanKind::Revert; // the switch back failed: the trial in the other slot goes on
        TEST_ASSERT_EQUAL_UINT8(1 - s, followUpSlot(plan));
    }
}

void test_a_refused_switch_back_is_followed_up() {
    bundle();
    InfoAnswer a = app(1);
    a.slots[1] = slot(true, false, false, 5, 0x33); // B runs another build on trial
    a.slots[0] = slot(true, true, false, 4, 0x11);  // A holds the only confirmed build
    const Plan plan = planUpdate(a, g_bundle);
    TEST_ASSERT_EQUAL(PlanKind::Revert, plan.kind);
    TEST_ASSERT_EQUAL_UINT8(0, plan.slot);
    // A's activations are used up: B resets into the bootloader, which refuses and waits. The follow-up aborts that wait.
    uint8_t out[RESPONSE_LEN];
    putResponse(out, CMD_ACTIVATE, STATUS_BAD_STATE, wire(ActivateReason::NoActivationLeft));
    TEST_ASSERT_EQUAL(Refusal::NoActivationLeft, refusalOf(out, a.who));
    TEST_ASSERT_EQUAL(FollowUpStep::Abort, followUpStep(bootloaderWaits(a.slots[0], a.slots[1]), false));
    // B runs again: the follow-up asks until it has confirmed itself, and the next start then sends into A.
    TEST_ASSERT_EQUAL(FollowUpStep::Ask, followUpStep(a, true));
    TEST_ASSERT_EQUAL_UINT8(followUpSlot(plan), a.running);
    a.slots[1].confirmed = true;
    const Plan next = planUpdate(a, g_bundle);
    TEST_ASSERT_EQUAL(PlanKind::Send, next.kind);
    TEST_ASSERT_EQUAL_UINT8(0, next.slot);
}

// ---- The module's answer to a refusal --------------------------------------------------------------------------------------
namespace {
void answerOf(uint8_t cmd, uint8_t status, uint32_t value, uint8_t out[RESPONSE_LEN]) { putResponse(out, cmd, status, value); }
} // namespace

void test_refusal_busy_only_from_the_application() {
    uint8_t out[RESPONSE_LEN];
    busyAnswer(CMD_BEGIN, out); // what UartOtaReceiverStm32.cpp sends
    TEST_ASSERT_EQUAL(Refusal::Busy, refusalOf(out, WHO_APPLICATION));
    busyAnswer(CMD_ACTIVATE, out);
    TEST_ASSERT_EQUAL(Refusal::Busy, refusalOf(out, WHO_APPLICATION));
    // The bootloader's ActivateReason::TransferRunning to ACTIVATE has the same value: it comes only from a bootloader that
    // already waited, and the module knows that from the INFO before.
    static_assert(wire(ActivateReason::TransferRunning) == wire(BusyReason::Busy), "the two share a value");
    answerOf(CMD_ACTIVATE, STATUS_BAD_STATE, wire(ActivateReason::TransferRunning), out);
    TEST_ASSERT_EQUAL(Refusal::Other, refusalOf(out, WHO_BOOTLOADER));
    // The bootloader's BAD_STATE to BEGIN (after an install or an activation) carries 0.
    answerOf(CMD_BEGIN, STATUS_BAD_STATE, 0, out);
    TEST_ASSERT_EQUAL(Refusal::Other, refusalOf(out, WHO_APPLICATION));
    TEST_ASSERT_EQUAL(Refusal::Other, refusalOf(out, WHO_BOOTLOADER));
    // Other statuses with the same value are not busy.
    answerOf(CMD_BEGIN, STATUS_BEGIN_FAILED, wire(BeginReason::Size), out);
    TEST_ASSERT_EQUAL(Refusal::Other, refusalOf(out, WHO_APPLICATION));
    answerOf(CMD_DATA, STATUS_BAD_STATE, 1, out);
    TEST_ASSERT_EQUAL(Refusal::Other, refusalOf(out, WHO_APPLICATION));
}

void test_refusal_no_activation_left_only_to_activate() {
    uint8_t out[RESPONSE_LEN];
    answerOf(CMD_ACTIVATE, STATUS_BAD_STATE, wire(ActivateReason::NoActivationLeft), out);
    TEST_ASSERT_EQUAL(Refusal::NoActivationLeft, refusalOf(out, WHO_BOOTLOADER));
    TEST_ASSERT_EQUAL(Refusal::NoActivationLeft, refusalOf(out, WHO_APPLICATION)); // the application reset into the bootloader
    const uint32_t others[] = {wire(ActivateReason::NotValid), wire(ActivateReason::NotConfirmed), wire(ActivateReason::Rejected),
                               wire(ActivateReason::OtherMd5)};
    for (uint32_t reason : others) {
        answerOf(CMD_ACTIVATE, STATUS_BAD_STATE, reason, out);
        TEST_ASSERT_EQUAL(Refusal::Other, refusalOf(out, WHO_BOOTLOADER));
    }
    answerOf(CMD_ACTIVATE, STATUS_WRITE_FAILED, wire(ActivateReason::ActivationWrite), out);
    TEST_ASSERT_EQUAL(Refusal::Other, refusalOf(out, WHO_BOOTLOADER));
    answerOf(CMD_BEGIN, STATUS_BAD_STATE, wire(ActivateReason::NoActivationLeft), out);
    TEST_ASSERT_EQUAL(Refusal::Other, refusalOf(out, WHO_BOOTLOADER));
}

void test_busy_retries_grow_and_end() {
    const uint32_t expected[] = {5000, 10000, 20000, 30000, 30000, 30000};
    static_assert(sizeof(expected) / sizeof(expected[0]) == BUSY_RETRIES, "one wait per try");
    TEST_ASSERT_EQUAL_UINT32(0, busyRetryDelayMs(0));
    for (uint8_t i = 0; i < BUSY_RETRIES; ++i)
        TEST_ASSERT_EQUAL_UINT32(expected[i], busyRetryDelayMs(static_cast<uint8_t>(i + 1)));
    TEST_ASSERT_EQUAL_UINT32(0, busyRetryDelayMs(BUSY_RETRIES + 1));
    TEST_ASSERT_EQUAL_UINT32(0, busyRetryDelayMs(255));
}

// The tries cover the controller's link-loss stop: GaggiMateController::loop() trips once the whole seconds since the last
// ping exceed PING_TIMEOUT_SECONDS (20), so 21 s after it, and runs every 250 ms; on the HSI fallback its clock is up to 8 %
// slow (section 2). The worst case for the module is a first refusal at once: later tries must come after that,
// with a margin.
void test_busy_retries_cover_the_link_loss_stop() {
    const uint32_t stopMs = (21000 + 250) * 108 / 100;
    uint32_t at = 0;
    uint8_t after = 0; // tries after the stop
    for (uint8_t refusals = 1; busyRetryDelayMs(refusals) != 0; ++refusals) {
        at += busyRetryDelayMs(refusals);
        after += at > stopMs + 5000 ? 1 : 0;
    }
    TEST_ASSERT_TRUE(after >= 3);          // and a few more for a link that drops at the stop, or a slow machine
    TEST_ASSERT_TRUE(at <= 3 * 60 * 1000); // bounded: the module gives up for this start
}

namespace {
// Slot A holds the module's slot A build, confirmed, and is free; B runs another build. planUpdate() gives Activate.
InfoAnswer activatePlan(bool bConfirmed) {
    bundle();
    InfoAnswer a = app(1);
    a.slots[0] = slot(true, true, false, 7, 0xA0);
    a.slots[1] = slot(true, bConfirmed, false, 9, 0x33);
    TEST_ASSERT_EQUAL(PlanKind::Activate, planUpdate(a, g_bundle).kind);
    return a;
}
} // namespace

void test_spent_slot_holds_while_the_slot_is_unchanged() {
    InfoAnswer a = activatePlan(true);
    const SpentSlot spent = spentSlot(a, 0);
    TEST_ASSERT_TRUE(spent.known);
    TEST_ASSERT_EQUAL_UINT8(0, spent.slot);
    TEST_ASSERT_EQUAL_UINT32(7, spent.seq);
    TEST_ASSERT_FALSE(spent.sendFailed);
    TEST_ASSERT_TRUE(stillSpent(spent, a));
    TEST_ASSERT_TRUE(keepSpent(spent, a, g_bundle));
    a.who = WHO_BOOTLOADER; // the same slot seen from the bootloader
    a.running = SLOT_NONE;
    TEST_ASSERT_TRUE(stillSpent(spent, a));
    a.slots[1] = slot(true, true, false, 11, 0x44); // the other slot changing does not matter
    TEST_ASSERT_TRUE(stillSpent(spent, a));

    InfoAnswer b = a;
    b.slots[0].seq = 12; // written again: an install gives it a new, higher sequence number
    TEST_ASSERT_FALSE(stillSpent(spent, b));
    b = a;
    b.slots[0].valid = false; // erased by a transfer's first chunk
    TEST_ASSERT_FALSE(stillSpent(spent, b));
    b = a;
    fillMd5(b.slots[0].md5, 0x55); // another build
    TEST_ASSERT_FALSE(stillSpent(spent, b));
    TEST_ASSERT_FALSE(stillSpent(SpentSlot{}, a));
    TEST_ASSERT_FALSE(stillSpent(spentSlot(a, SLOT_NONE), a));

    // The module carries another build: forgotten, although the slot is unchanged.
    fillMd5(g_bundle[0], 0xC0);
    TEST_ASSERT_TRUE(stillSpent(spent, a));
    TEST_ASSERT_FALSE(keepSpent(spent, a, g_bundle));
}

void test_activate_step() {
    InfoAnswer a = activatePlan(true);
    TEST_ASSERT_EQUAL(ActivateStep::Activate, activateStep(a, 0, SpentSlot{}));
    SpentSlot spent = spentSlot(a, 0);
    TEST_ASSERT_EQUAL(ActivateStep::Send, activateStep(a, 0, spent)); // B confirmed: writing A loses nothing
    spent.sendFailed = true;
    TEST_ASSERT_EQUAL(ActivateStep::Stop, activateStep(a, 0, spent));
    // A record of another slot, or of this slot before it was written again, is no reason to skip ACTIVATE.
    TEST_ASSERT_EQUAL(ActivateStep::Activate, activateStep(a, 1, spent));
    InfoAnswer written = a;
    written.slots[0].seq = 12;
    TEST_ASSERT_EQUAL(ActivateStep::Activate, activateStep(written, 0, spent));

    // B runs on trial: A is the only confirmed build, so nothing is sent into it, whatever the record says.
    a = activatePlan(false);
    spent = spentSlot(a, 0);
    TEST_ASSERT_EQUAL(ActivateStep::Wait, activateStep(a, 0, spent));
    a.slots[1].confirmed = true; // the trial confirmed itself: a later start sends
    TEST_ASSERT_EQUAL(ActivateStep::Send, activateStep(a, 0, spent));
    a.slots[1].confirmed = false;
    a.slots[1].rejected = true; // nothing to fall back to in B either: the bootloader starts A, nothing to send
    TEST_ASSERT_EQUAL(ActivateStep::Wait, activateStep(a, 0, spent));
}

// The fallback transfer goes only where the bootloader itself would take it: never into the only confirmed build
// (gm_slots::lastConfirmed(), which bootloader v3 refuses and v2 does not), for every slot state in which the plan is Activate.
void test_activate_fallback_sends_exactly_when_the_bootloader_would_take_it() {
    namespace gs = gm_slots;
    bundle();
    int sends = 0;
    int waits = 0;
    for (unsigned bits = 0; bits < 64; ++bits) {
        gs::SlotState states[gs::SLOT_COUNT];
        for (uint8_t s = 0; s < gs::SLOT_COUNT; ++s) {
            const unsigned b = bits >> (3 * s);
            states[s].valid = (b & 1) != 0;
            states[s].confirmed = states[s].valid && (b & 2) != 0;
            states[s].rejected = states[s].valid && (b & 4) != 0;
            states[s].seq = states[s].valid ? 4u + s : 0u;
        }
        for (int newerA = 0; newerA < 2; ++newerA) {
            if (newerA && states[gs::SLOT_A].valid)
                states[gs::SLOT_A].seq = 9;
            InfoAnswer a;
            a.who = WHO_BOOTLOADER;
            a.running = SLOT_NONE;
            a.free = gs::freeSlotFor(states);
            for (uint8_t s = 0; s < gs::SLOT_COUNT; ++s)
                a.slots[s] = slot(states[s].valid, states[s].confirmed, states[s].rejected, states[s].seq,
                                  s == a.free ? 0xA0 + 0x10 * s : 0x40);
            const Plan plan = planUpdate(a, g_bundle);
            if (plan.kind != PlanKind::Activate)
                continue;
            const ActivateStep step = activateStep(a, plan.slot, spentSlot(a, plan.slot));
            const bool refused = gs::lastConfirmed(states, a.free);
            TEST_ASSERT_EQUAL_MESSAGE(refused, step == ActivateStep::Wait, "fallback and bootloader disagree");
            TEST_ASSERT_EQUAL_MESSAGE(!refused, step == ActivateStep::Send, "fallback and bootloader disagree");
            sends += step == ActivateStep::Send ? 1 : 0;
            waits += step == ActivateStep::Wait ? 1 : 0;
        }
    }
    TEST_ASSERT_TRUE(sends > 0);
    TEST_ASSERT_TRUE(waits > 0);
}

// ---- The rejection note's count --------------------------------------------------------------------------------------------
static_assert(REJECTED_CRASHED == gm_slots::REJECT_CRASHED && REJECTED_NEVER_CONFIRMED == gm_slots::REJECT_NEVER_CONFIRMED,
              "the module names the bootloader's reject reasons");

void test_failed_trials_by_reason() {
    SlotInfo s = slot(true, false, false, 5, 0xB0);
    s.bootsUsed = 3;
    s.failures = 2;
    TEST_ASSERT_EQUAL_UINT8(2, failedTrials(s)); // not rejected: the boot words
    s.rejected = true;
    s.rejectReason = REJECTED_CRASHED;
    TEST_ASSERT_EQUAL_UINT8(3, failedTrials(s)); // the rejecting crash is not a boot word
    s.bootsUsed = 10;
    s.failures = 1;
    s.rejectReason = REJECTED_NEVER_CONFIRMED;
    TEST_ASSERT_EQUAL_UINT8(10, failedTrials(s));
    s.rejectReason = 0xFF; // torn or unknown: what the boot words say
    TEST_ASSERT_EQUAL_UINT8(1, failedTrials(s));
}

namespace {

std::string rejectionOf(const SlotInfo &s) {
    char text[gm::REJECTION_TEXT_LEN];
    gm::rejectionText(s, text, sizeof(text));
    return text;
}

} // namespace

void test_rejection_text_gives_boots_and_failures_apart() {
    SlotInfo s = slot(true, false, true, 5, 0xB0);
    s.rejectReason = REJECTED_CRASHED;
    s.bootsUsed = 5;
    s.failures = 2;
    TEST_ASSERT_EQUAL_STRING("rejected for crashing: 5 boots, 3 ended in a watchdog reset", rejectionOf(s).c_str());
    // Never confirmed: no failure implied, only the watchdog resets the boot words recorded.
    s.rejectReason = REJECTED_NEVER_CONFIRMED;
    s.bootsUsed = 10;
    s.failures = 0;
    TEST_ASSERT_EQUAL_STRING("rejected, not confirmed in 10 boots", rejectionOf(s).c_str());
    s.failures = 1;
    TEST_ASSERT_EQUAL_STRING("rejected, not confirmed in 10 boots (1 watchdog reset before the last)", rejectionOf(s).c_str());
    s.failures = 2;
    TEST_ASSERT_EQUAL_STRING("rejected, not confirmed in 10 boots (2 watchdog resets before the last)", rejectionOf(s).c_str());
    s.rejectReason = 0xFF;
    TEST_ASSERT_EQUAL_STRING("rejected (reason 255): 10 boots, 2 ended in a watchdog reset", rejectionOf(s).c_str());
}

void test_rejection_text_fits_its_buffer() {
    SlotInfo s = slot(true, false, true, 5, 0xB0);
    s.bootsUsed = 255;
    s.failures = 255;
    const uint8_t reasons[] = {REJECTED_CRASHED, REJECTED_NEVER_CONFIRMED, 0xFF};
    for (uint8_t reason : reasons) {
        s.rejectReason = reason;
        char text[gm::REJECTION_TEXT_LEN];
        gm::rejectionText(s, text, sizeof(text));
        // Not cut: the longest text, with three-digit counts and reason, leaves room.
        TEST_ASSERT_TRUE(strlen(text) + 1 < sizeof(text));
    }
    char small[8];
    s.rejectReason = REJECTED_NEVER_CONFIRMED;
    gm::rejectionText(s, small, sizeof(small));
    TEST_ASSERT_EQUAL_STRING("rejecte", small); // cut and still terminated
}

namespace {

uint32_t g_headers[gm_slots::SLOT_COUNT][gm_slots::HEADER_WORDS];

// Slot A confirmed, slot B just installed and on trial: the flag words as the bootloader writes them, the rest erased.
void installed() {
    for (auto &header : g_headers)
        for (uint32_t &word : header)
            word = gm_slots::ERASED;
    g_headers[0][gm_slots::H_SEQ] = 4;
    g_headers[0][gm_slots::H_CONFIRMED] = gm_slots::CONFIRM_VALUE;
    g_headers[1][gm_slots::H_SEQ] = 5;
}

// One reset, decided and written as the bootloader does it. Returns the slot that starts.
uint8_t boot(bool watchdog) {
    gm_slots::SlotState states[gm_slots::SLOT_COUNT];
    for (uint8_t s = 0; s < gm_slots::SLOT_COUNT; ++s)
        states[s] = gm_slots::slotState(g_headers[s], true);
    const gm_slots::Decision d = gm_slots::decide(states, gm_slots::MODE_NONE, watchdog ? gm_slots::RESET_IWDG : 0);
    for (uint8_t i = 0; i < d.writeCount; ++i)
        g_headers[d.writes[i].slot][d.writes[i].word] = d.writes[i].value;
    return d.slot;
}

SlotInfo infoOfB() { return gm_slots::slotInfo(g_headers[1], gm_slots::slotState(g_headers[1], true)); }

} // namespace

void test_failed_trials_of_a_crash_loop() {
    // A build that crashes at every boot (GM_STM32_TEST_FAULT_EVERY_BOOT). Its first start follows the bootloader's own reset
    // after the install.
    installed();
    TEST_ASSERT_EQUAL_UINT8(1, boot(false));
    TEST_ASSERT_EQUAL_UINT8(1, boot(true));
    TEST_ASSERT_EQUAL_UINT8(1, boot(true));
    TEST_ASSERT_EQUAL_UINT8(0, boot(true)); // the third crash rejects it
    const SlotInfo b = infoOfB();
    TEST_ASSERT_TRUE(b.rejected);
    TEST_ASSERT_EQUAL_UINT8(REJECTED_CRASHED, b.rejectReason);
    TEST_ASSERT_EQUAL_UINT8(2, b.failures); // the boot words miss the rejecting crash, which failedTrials() adds
    TEST_ASSERT_EQUAL_UINT8(gm_slots::MAX_FAILURES, failedTrials(b));
    TEST_ASSERT_EQUAL_STRING("rejected for crashing: 3 boots, 3 ended in a watchdog reset", rejectionOf(b).c_str());
}

void test_failed_trials_of_a_build_that_never_confirms() {
    installed();
    for (uint8_t i = 0; i < gm_slots::MAX_BOOTS; ++i)
        TEST_ASSERT_EQUAL_UINT8(1, boot(i == 4)); // one crash among them
    TEST_ASSERT_EQUAL_UINT8(0, boot(false));
    const SlotInfo b = infoOfB();
    TEST_ASSERT_EQUAL_UINT8(REJECTED_NEVER_CONFIRMED, b.rejectReason);
    TEST_ASSERT_EQUAL_UINT8(1, b.failures);
    TEST_ASSERT_EQUAL_UINT8(gm_slots::MAX_BOOTS, failedTrials(b));
    TEST_ASSERT_EQUAL_STRING("rejected, not confirmed in 10 boots (1 watchdog reset before the last)", rejectionOf(b).c_str());
}

// Ten clean starts that never confirm (switched off within 60 s, or no module): the note implies no failure.
void test_rejection_text_of_clean_boots_that_never_confirm() {
    installed();
    for (uint8_t i = 0; i < gm_slots::MAX_BOOTS; ++i)
        TEST_ASSERT_EQUAL_UINT8(1, boot(false));
    TEST_ASSERT_EQUAL_UINT8(0, boot(false));
    const SlotInfo b = infoOfB();
    TEST_ASSERT_EQUAL_UINT8(REJECTED_NEVER_CONFIRMED, b.rejectReason);
    TEST_ASSERT_EQUAL_UINT8(0, b.failures);
    TEST_ASSERT_EQUAL_STRING("rejected, not confirmed in 10 boots", rejectionOf(b).c_str());
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_info_answer_bytes_are_pinned);
    RUN_TEST(test_info_round_trip);
    RUN_TEST(test_info_version_is_nul_padded_and_terminated);
    RUN_TEST(test_info_decode_refuses_what_is_not_an_answer);
    RUN_TEST(test_activate_request_bytes);
    RUN_TEST(test_app_info_begin_and_activate);
    RUN_TEST(test_app_refuses_malformed_begin_and_activate);
    RUN_TEST(test_app_answers_data_end_abort_as_the_refusal_did);
    RUN_TEST(test_app_ignores_unknown_empty_and_oversized);
    RUN_TEST(test_busy_answer_bytes);
    RUN_TEST(test_plan_up_to_date_when_the_running_slot_holds_the_build);
    RUN_TEST(test_plan_send_to_the_free_slot);
    RUN_TEST(test_plan_activate_a_confirmed_copy);
    RUN_TEST(test_plan_never_resends_a_rejected_image);
    RUN_TEST(test_plan_from_the_bootloader);
    RUN_TEST(test_plan_uses_the_build_for_each_slot);
    RUN_TEST(test_plan_reverts_before_erasing_the_last_confirmed_build);
    RUN_TEST(test_plan_sends_when_something_confirmed_stays);
    RUN_TEST(test_plan_reverts_exactly_when_the_bootloader_would_refuse);
    RUN_TEST(test_follow_up_asks_an_application_again);
    RUN_TEST(test_follow_up_aborts_a_bootloader_that_holds_a_slot_to_start);
    RUN_TEST(test_follow_up_leaves_a_bootloader_with_nothing_to_start_alone);
    RUN_TEST(test_follow_up_aborts_whenever_the_bootloader_would_start_a_slot);
    RUN_TEST(test_start_check_still_sends_to_a_bootloader_with_no_valid_slot);
    RUN_TEST(test_follow_up_slot);
    RUN_TEST(test_a_refused_switch_back_is_followed_up);
    RUN_TEST(test_refusal_busy_only_from_the_application);
    RUN_TEST(test_refusal_no_activation_left_only_to_activate);
    RUN_TEST(test_busy_retries_grow_and_end);
    RUN_TEST(test_busy_retries_cover_the_link_loss_stop);
    RUN_TEST(test_spent_slot_holds_while_the_slot_is_unchanged);
    RUN_TEST(test_activate_step);
    RUN_TEST(test_activate_fallback_sends_exactly_when_the_bootloader_would_take_it);
    RUN_TEST(test_failed_trials_by_reason);
    RUN_TEST(test_failed_trials_of_a_crash_loop);
    RUN_TEST(test_failed_trials_of_a_build_that_never_confirms);
    RUN_TEST(test_rejection_text_gives_boots_and_failures_apart);
    RUN_TEST(test_rejection_text_fits_its_buffer);
    RUN_TEST(test_rejection_text_of_clean_boots_that_never_confirm);
    return UNITY_END();
}
