#pragma once
// The bootloader's receiver (firmware-update.md 7): it answers the module's requests on the OTA channel (UartOta.h,
// UartOtaSlots.h) and writes the image into the free slot. Pure: the flash is a template parameter, backed by the bootloader's
// registers in fork/stm32/bootloader/boot_update.cpp and by a byte array in test/fork/test_boot_receiver.
// Invariants: BEGIN erases nothing, and a duplicate BEGIN (same size and MD5) resumes the transfer. BEGIN is refused while the
// free slot holds the only confirmed image (gm_slots::lastConfirmed()), so the board never has nothing confirmed to fall back
// on. A sector is erased when the first chunk that reaches it arrives, the header sector first, so the slot is invalid from the
// first erase on. END verifies the image read back from flash, writes the header's fixed part and the magic last, and the image
// starts on trial. After an install, an activation, an ABORT, a failed END or a refused BEGIN, after() == Reset and the next
// boot's decide() starts the newest valid slot.
#include "gm_md5.h"
#include "gm_slots_ota.h"

namespace gm_boot_receiver {

namespace gs = gm_slots;
namespace ota = gm_uart_ota;

enum class After : uint8_t { Stay, Reset };

// Flash, the template parameter:
//   const uint8_t *map(uint32_t address) const             memory-mapped read
//   bool eraseSector(uint8_t sector)                        false on an error; calls back to keep the link alive while busy
//   bool programWords(uint32_t address, const uint32_t *words, uint32_t count)   false on an error or a read-back mismatch
//   uint32_t imageCrc(uint32_t address, uint32_t size)      gm_slots::crc32Image() of that flash
//   void service()                                          keepalives and the watchdog during long work
// Requests that arrive while the flash is busy never reach handle(): the bootloader drops them, and the sender's retransmit is
// answered (7.5 step 3).
template <class Flash> class Receiver {
  public:
    Receiver(Flash &flash, const gs::SlotState states[gs::SLOT_COUNT], uint32_t bootloaderVersion)
        : flash_(flash), bootloaderVersion_(bootloaderVersion) {
        for (uint8_t slot = 0; slot < gs::SLOT_COUNT; ++slot) {
            states_[slot] = states[slot];
            if (states[slot].valid && states[slot].seq > maxSeq_)
                maxSeq_ = states[slot].seq;
        }
        free_ = gs::freeSlotFor(states_);
    }

    // One request; writes the answer to `out` and returns its length (0: no answer). `cap` must hold an INFO answer.
    size_t handle(const uint8_t *request, size_t length, uint8_t *out, size_t cap) {
        if (request == nullptr || length == 0 || out == nullptr || cap < ota::INFO_RESPONSE_LEN)
            return 0;
        switch (request[0]) {
        case ota::CMD_INFO:
            return info(out, cap);
        case ota::CMD_BEGIN:
            return begin(request, length, out);
        case ota::CMD_DATA:
            return data(request, length, out);
        case ota::CMD_END:
            return end(out);
        case ota::CMD_ABORT:
            if (!done_) {
                active_ = false;
                after_ = After::Reset; // the module gave up: start the newest valid slot
            }
            return respond(out, ota::CMD_ABORT, ota::STATUS_OK, 0);
        case ota::CMD_ACTIVATE:
            return activate(request, length, out);
        default:
            return 0;
        }
    }

    After after() const { return after_; }
    uint8_t freeSlot() const { return free_; }
    bool transferActive() const { return active_; }
    uint32_t written() const { return written_; }
    uint8_t erasedSectors() const { return erased_; }

  private:
    Flash &flash_;
    uint32_t bootloaderVersion_;
    gs::SlotState states_[gs::SLOT_COUNT];
    uint32_t maxSeq_ = 0;
    uint8_t free_ = gs::SLOT_A;
    After after_ = After::Stay;
    bool done_ = false; // installed or activated: only INFO and repeats until the reset

    bool active_ = false;
    uint32_t size_ = 0;
    uint32_t written_ = 0;
    uint32_t lastChunk_ = 0;
    uint8_t md5_[ota::MD5_LEN] = {};
    uint8_t erased_ = 0; // one bit per sector erased by this transfer

    static size_t respond(uint8_t *out, uint8_t cmd, uint8_t status, uint32_t value) {
        ota::putResponse(out, cmd, status, value);
        return ota::RESPONSE_LEN;
    }

    const uint32_t *header(uint8_t slot) const { return reinterpret_cast<const uint32_t *>(flash_.map(gs::SLOT_BASE[slot])); }

    size_t info(uint8_t *out, size_t cap) {
        ota::InfoAnswer answer;
        answer.who = ota::WHO_BOOTLOADER;
        answer.running = ota::SLOT_NONE;
        answer.free = free_;
        answer.bootloaderVersion = bootloaderVersion_;
        for (uint8_t slot = 0; slot < gs::SLOT_COUNT; ++slot)
            answer.slots[slot] = gs::slotInfo(header(slot), states_[slot]);
        return ota::encodeInfo(answer, out, cap);
    }

    size_t begin(const uint8_t *request, size_t length, uint8_t *out) {
        if (length < ota::BEGIN_LEN)
            return respond(out, ota::CMD_BEGIN, ota::STATUS_MALFORMED, 0);
        if (done_)
            return respond(out, ota::CMD_BEGIN, ota::STATUS_BAD_STATE, 0);
        const uint32_t size = ota::getU32(request + 1);
        const uint8_t *md5 = request + 5;
        if (active_ && size == size_ && ota::sameMd5(md5, md5_))
            return respond(out, ota::CMD_BEGIN, ota::STATUS_OK, written_); // a duplicate: carry on (7.5 step 2)
        if (gs::lastConfirmed(states_, free_)) {
            // The newest image runs on trial and the free slot holds the only confirmed one. The module switches back to that
            // one with ACTIVATE first; then the trial's slot is free and nothing confirmed is lost. A sender that does not
            // know this refusal sends no ABORT, so the bootloader leaves at once and the trial starts again.
            active_ = false;
            after_ = After::Reset;
            return respond(out, ota::CMD_BEGIN, ota::STATUS_BEGIN_FAILED, ota::wire(ota::BeginReason::LastConfirmed));
        }
        if (size == 0 || size > gs::imageRoom(free_)) {
            active_ = false;
            return respond(out, ota::CMD_BEGIN, ota::STATUS_BEGIN_FAILED, ota::wire(ota::BeginReason::Size));
        }
        active_ = true;
        size_ = size;
        for (size_t i = 0; i < ota::MD5_LEN; ++i)
            md5_[i] = md5[i];
        written_ = 0;
        lastChunk_ = 0;
        erased_ = 0; // anything written so far is erased again before it is written over
        return respond(out, ota::CMD_BEGIN, ota::STATUS_OK, 0);
    }

    size_t refuse(uint8_t *out, uint8_t cmd, uint8_t status, uint32_t reason) {
        active_ = false; // as upstream's receiver: a failed write ends the transfer, and the sender sends ABORT
        return respond(out, cmd, status, reason);
    }

    size_t data(const uint8_t *request, size_t length, uint8_t *out) {
        if (!active_ || done_)
            return respond(out, ota::CMD_DATA, ota::STATUS_BAD_STATE, 0);
        if (length <= ota::DATA_HEADER_LEN || length > ota::DATA_HEADER_LEN + ota::CHUNK_SIZE)
            return respond(out, ota::CMD_DATA, ota::STATUS_MALFORMED, written_);
        const uint32_t offset = ota::getU32(request + 1);
        const uint8_t *bytes = request + ota::DATA_HEADER_LEN;
        const uint32_t count = static_cast<uint32_t>(length - ota::DATA_HEADER_LEN);
        if (offset + count == written_ && count == lastChunk_)
            return respond(out, ota::CMD_DATA, ota::STATUS_OK, written_); // a repeat: its answer was lost
        if (offset != written_ || count > size_ - offset)
            return respond(out, ota::CMD_DATA, ota::STATUS_BAD_OFFSET, written_);
        if (offset % 4 != 0 || (count % 4 != 0 && offset + count != size_))
            return refuse(out, ota::CMD_DATA, ota::STATUS_WRITE_FAILED, ota::wire(ota::WriteReason::Alignment));
        if (offset == 0) { // 7.5 step 4: a program for the free slot, checked before anything is erased
            if (count < 8 || !gs::vectorTableFits(free_, size_, ota::getU32(bytes), ota::getU32(bytes + 4)))
                return refuse(out, ota::CMD_DATA, ota::STATUS_WRITE_FAILED, ota::wire(ota::WriteReason::NotForSlot));
        }

        uint32_t words[ota::CHUNK_SIZE / 4];
        const uint32_t wordCount = (count + 3) / 4;
        for (uint32_t i = 0; i < wordCount; ++i) {
            uint32_t word = gs::ERASED; // the last word is padded with 0xFF, as crc32Image() pads it
            for (uint32_t b = 0; b < 4 && 4 * i + b < count; ++b)
                word = (word & ~(0xFFu << (8 * b))) | static_cast<uint32_t>(bytes[4 * i + b]) << (8 * b);
            words[i] = word;
        }

        const uint32_t address = gs::vectorTableAddress(free_) + offset;
        const uint8_t first = gs::sectorOf(address);
        const uint8_t last = gs::sectorOf(address + count - 1);
        if (first < gs::SLOT_FIRST_SECTOR[free_] || last > gs::slotLastSector(free_))
            return refuse(out, ota::CMD_DATA, ota::STATUS_WRITE_FAILED,
                          ota::wire(ota::WriteReason::Erase)); // never outside the free slot
        for (uint8_t sector = first; sector <= last; ++sector) {
            if ((erased_ & (1u << sector)) != 0)
                continue;
            states_[free_].valid = false; // from the first erase on, the slot is invalid
            if (!flash_.eraseSector(sector))
                return refuse(out, ota::CMD_DATA, ota::STATUS_WRITE_FAILED, ota::wire(ota::WriteReason::Erase));
            erased_ = static_cast<uint8_t>(erased_ | (1u << sector));
        }
        if (!flash_.programWords(address, words, wordCount))
            return refuse(out, ota::CMD_DATA, ota::STATUS_WRITE_FAILED, ota::wire(ota::WriteReason::Program));
        written_ += count;
        lastChunk_ = count;
        return respond(out, ota::CMD_DATA, ota::STATUS_OK, written_);
    }

    size_t end(uint8_t *out) {
        if (done_)
            return respond(out, ota::CMD_END, ota::STATUS_OK, written_); // END repeated: its answer was lost
        if (!active_ || written_ != size_)
            return respond(out, ota::CMD_END, ota::STATUS_BAD_STATE, written_);
        active_ = false;
        after_ = After::Reset; // installed or not, the bootloader leaves, and the newest valid slot starts
        const uint32_t start = gs::vectorTableAddress(free_);
        const uint8_t *image = flash_.map(start);

        gm_md5::Context md5;
        for (uint32_t offset = 0; offset < size_; offset += ota::CHUNK_SIZE) {
            const uint32_t step = size_ - offset < ota::CHUNK_SIZE ? size_ - offset : ota::CHUNK_SIZE;
            md5.update(image + offset, step);
            flash_.service();
        }
        uint8_t digest[gm_md5::DIGEST_LEN];
        md5.finish(digest);
        if (!ota::sameMd5(digest, md5_))
            return respond(out, ota::CMD_END, ota::STATUS_VERIFY_FAILED, ota::wire(ota::VerifyReason::Md5));

        const long infoOffset = gs::findImageInfo(image, size_);
        if (infoOffset < 0)
            return respond(out, ota::CMD_END, ota::STATUS_VERIFY_FAILED, ota::wire(ota::VerifyReason::NoImageInfo));
        const auto *imageInfo = reinterpret_cast<const gs::ImageInfo *>(image + infoOffset);
        if (imageInfo->slot != free_)
            return respond(out, ota::CMD_END, ota::STATUS_VERIFY_FAILED, ota::wire(ota::VerifyReason::WrongSlot));
        if (imageInfo->infoVersion < gs::IMAGE_INFO_VERSION || imageInfo->layout > gs::LAYOUT)
            return respond(out, ota::CMD_END, ota::STATUS_VERIFY_FAILED, ota::wire(ota::VerifyReason::NewerLayout));
        if (!gs::vectorTableFits(free_, size_, ota::getU32(image), ota::getU32(image + 4)))
            return respond(out, ota::CMD_END, ota::STATUS_VERIFY_FAILED, ota::wire(ota::VerifyReason::VectorTable));
        flash_.service();

        gs::HeaderFields fields{};
        fields.seq = maxSeq_ + 1;
        fields.size = size_;
        fields.imageCrc = flash_.imageCrc(start, size_);
        for (size_t i = 0; i < ota::MD5_LEN; ++i)
            fields.md5[i] = md5_[i];
        fields.slot = free_;
        char version[gs::VERSION_BYTES + 1];
        for (uint8_t i = 0; i < gs::VERSION_BYTES; ++i)
            version[i] = imageInfo->version[i];
        version[gs::VERSION_BYTES] = '\0';
        fields.version = version;
        uint32_t fresh[gs::HEADER_WORDS];
        gs::buildHeader(fresh, fields);
        // 4.1: the fixed part, then the magic last, so a power cut before the magic leaves the slot invalid.
        const uint32_t base = gs::SLOT_BASE[free_];
        if (!flash_.programWords(base + 4 * gs::H_LAYOUT, fresh + gs::H_LAYOUT, gs::H_HEADER_CRC - gs::H_LAYOUT + 1) ||
            !flash_.programWords(base + 4 * gs::H_MAGIC, fresh + gs::H_MAGIC, 1) ||
            gs::checkHeader(header(free_), free_) != gs::HeaderCheck::Ok)
            return respond(out, ota::CMD_END, ota::STATUS_VERIFY_FAILED, ota::wire(ota::VerifyReason::HeaderWrite));
        states_[free_] = gs::slotState(header(free_), true);
        done_ = true;
        return respond(out, ota::CMD_END, ota::STATUS_OK, written_);
    }

    // Switches back to a slot that is valid, confirmed, not rejected and holds the MD5 asked for, with no transfer (SQ-02 D8): it
    // writes the slot's next activation pair, which makes that slot the newest at the next boot.
    size_t activate(const uint8_t *request, size_t length, uint8_t *out) {
        if (length < ota::ACTIVATE_LEN || request[1] >= gs::SLOT_COUNT)
            return respond(out, ota::CMD_ACTIVATE, ota::STATUS_MALFORMED, 0);
        if (done_ || active_)
            return respond(out, ota::CMD_ACTIVATE, ota::STATUS_BAD_STATE, ota::wire(ota::ActivateReason::TransferRunning));
        const uint8_t slot = request[1];
        const gs::SlotState &state = states_[slot];
        if (!state.valid)
            return respond(out, ota::CMD_ACTIVATE, ota::STATUS_BAD_STATE, ota::wire(ota::ActivateReason::NotValid));
        if (state.rejected)
            return respond(out, ota::CMD_ACTIVATE, ota::STATUS_BAD_STATE, ota::wire(ota::ActivateReason::Rejected));
        if (!state.confirmed)
            return respond(out, ota::CMD_ACTIVATE, ota::STATUS_BAD_STATE, ota::wire(ota::ActivateReason::NotConfirmed));
        const uint32_t *words = header(slot);
        const ota::SlotInfo reported = gs::slotInfo(words, state);
        if (!ota::sameMd5(reported.md5, request + 2))
            return respond(out, ota::CMD_ACTIVATE, ota::STATUS_BAD_STATE, ota::wire(ota::ActivateReason::OtherMd5));
        uint8_t pair = 0;
        while (pair < gs::ACTIVATION_PAIRS &&
               (gs::isSet(words[gs::H_ACTIVATIONS + 2 * pair]) || gs::isSet(words[gs::H_ACTIVATIONS + 2 * pair + 1])))
            ++pair;
        if (pair == gs::ACTIVATION_PAIRS)
            return respond(out, ota::CMD_ACTIVATE, ota::STATUS_BAD_STATE, ota::wire(ota::ActivateReason::NoActivationLeft));
        uint32_t seq = 0;
        for (uint8_t s = 0; s < gs::SLOT_COUNT; ++s)
            if (states_[s].valid && states_[s].seq > seq)
                seq = states_[s].seq;
        ++seq;
        const uint32_t value[2] = {seq, ~seq};
        after_ = After::Reset; // written or torn, the next boot decides; a torn pair is ignored (section 9)
        if (!flash_.programWords(gs::SLOT_BASE[slot] + 4 * (gs::H_ACTIVATIONS + 2 * pair), value, 2))
            return respond(out, ota::CMD_ACTIVATE, ota::STATUS_WRITE_FAILED, ota::wire(ota::ActivateReason::ActivationWrite));
        states_[slot].seq = gs::effectiveSeq(words);
        done_ = true;
        return respond(out, ota::CMD_ACTIVATE, ota::STATUS_OK, seq);
    }
};

} // namespace gm_boot_receiver
