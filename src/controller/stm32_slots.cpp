// STM32 port: what a slot build of the controller adds for the bootloader (docs/fork/STM32-PORT.md 13.3 and 13.5). The image
// info block, which tells the bootloader and scripts/gm_slot_header.py what the image is; the confirm of a trial image; and
// the INFO answer and the reset into the bootloader for the OTA channel's receiver (13.6). Not in controller-stm32-blackpill,
// which runs without a bootloader.
#if defined(GM_PLATFORM_STM32) && defined(GM_STM32_SLOTS)

#include <Arduino.h>
#include <gm_slots.h>
#include <gm_slots_logic.h>
#include <gm_slots_ota.h>
#include <stdint.h>
#include <version.h>

namespace gs = gm_slots;

#ifndef GM_STM32_SLOT
#error "a slot build sets -DGM_STM32_SLOT=0 (slot A) or 1 (slot B)"
#endif
static_assert(GM_STM32_SLOT == gs::SLOT_A || GM_STM32_SLOT == gs::SLOT_B, "GM_STM32_SLOT is 0 (slot A) or 1 (slot B)");
static_assert(sizeof(BUILD_GIT_VERSION) <= gs::VERSION_BYTES, "the version stamp does not fit the image info block");

// 13.3. Found by scanning the image for its magic, so it can sit anywhere 16 B aligned. gm_slots_poll() refers to it, which
// keeps --gc-sections from dropping it; scripts/stm32_slot_image.py fails the build if it is missing.
extern "C" __attribute__((used, aligned(16))) const gs::ImageInfo gm_image_info = {
    gs::IMAGE_INFO_MAGIC, ~gs::IMAGE_INFO_MAGIC, gs::IMAGE_INFO_VERSION, GM_STM32_SLOT, static_cast<uint8_t>(gs::LAYOUT),
    0,                    0,                     BUILD_GIT_VERSION};

namespace {

constexpr unsigned long CONFIRM_AFTER_MS = 60000; // 13.5: the image must have run this long in good health
constexpr uint32_t UNLOCK_KEY1 = 0x45670123u;
constexpr uint32_t UNLOCK_KEY2 = 0xCDEF89ABu;
constexpr uint32_t FLASH_ERRORS =
    FLASH_SR_OPERR | FLASH_SR_WRPERR | FLASH_SR_PGAERR | FLASH_SR_PGPERR | FLASH_SR_PGSERR | FLASH_SR_RDERR;

const char SLOT_NAME = GM_STM32_SLOT == gs::SLOT_A ? 'A' : 'B';
bool finished = false; // confirmed, found confirmed, or nothing to confirm
bool reported = false;

const uint32_t *ownHeader() { return reinterpret_cast<const uint32_t *>(gs::SLOT_BASE[GM_STM32_SLOT]); }

const char *checkName(gs::HeaderCheck check) {
    switch (check) {
    case gs::HeaderCheck::Ok:
        return "ok";
    case gs::HeaderCheck::NoMagic:
        return "no magic";
    case gs::HeaderCheck::BadLayout:
        return "unknown layout";
    case gs::HeaderCheck::BadHeaderCrc:
        return "bad header CRC";
    case gs::HeaderCheck::BadSize:
        return "bad size";
    case gs::HeaderCheck::WrongSlot:
        return "for the other slot";
    }
    return "?";
}

// One word, as the bootloader writes its flag words: unlock, 32-bit parallelism, write, wait, lock. The CPU waits on the flash
// for 16 to 100 us (13.1), inside a critical section so nothing else touches the flash interface meanwhile. The data cache may
// hold the word as it was, erased, so it is reset afterwards. Returns FLASH_SR's error bits, 0 on success.
uint32_t programWord(volatile uint32_t *word, uint32_t value) {
    taskENTER_CRITICAL();
    while ((FLASH->SR & FLASH_SR_BSY) != 0u) {
    }
    FLASH->SR = FLASH_SR_EOP | FLASH_ERRORS;
    if ((FLASH->CR & FLASH_CR_LOCK) != 0u) {
        FLASH->KEYR = UNLOCK_KEY1;
        FLASH->KEYR = UNLOCK_KEY2;
    }
    FLASH->CR = (FLASH->CR & ~(FLASH_CR_PSIZE | FLASH_CR_SER | FLASH_CR_MER)) | FLASH_CR_PSIZE_1 | FLASH_CR_PG;
    *word = value;
    __DSB();
    while ((FLASH->SR & FLASH_SR_BSY) != 0u) {
    }
    const uint32_t errors = FLASH->SR & FLASH_ERRORS;
    FLASH->CR &= ~FLASH_CR_PG;
    FLASH->CR |= FLASH_CR_LOCK;
    if ((FLASH->ACR & FLASH_ACR_DCEN) != 0u) {
        FLASH->ACR &= ~FLASH_ACR_DCEN;
        FLASH->ACR |= FLASH_ACR_DCRST;
        FLASH->ACR &= ~FLASH_ACR_DCRST;
        FLASH->ACR |= FLASH_ACR_DCEN;
    }
    taskEXIT_CRITICAL();
    return errors;
}

// One line at the first poll: which slot, the header's state, and the bootloader that started this image.
bool report() {
    const uint32_t *header = ownHeader();
    const gs::HeaderCheck check = gs::checkHeader(header, GM_STM32_SLOT);
    const uint32_t *blInfo = reinterpret_cast<const uint32_t *>(gs::BL_INFO_ADDRESS);
    const bool bootloader = blInfo[0] == gs::BL_INFO_MAGIC && blInfo[2] == ~gs::BL_INFO_MAGIC;
    if (check != gs::HeaderCheck::Ok) {
        gm_log('W', "slots", "slot %c: image %s, header %s, bootloader %s: nothing to confirm", SLOT_NAME,
               gm_image_info.version, checkName(check), bootloader ? "found" : "missing");
        return false;
    }
    const gs::SlotState state = gs::slotState(header, true);
    gm_log('I', "slots", "slot %c: image %s, seq %lu, %s, %u boots on trial (%u failed), bootloader v%lu", SLOT_NAME,
           gm_image_info.version, static_cast<unsigned long>(state.seq), state.confirmed ? "confirmed" : "on trial",
           static_cast<unsigned>(state.bootsUsed), static_cast<unsigned>(state.failures),
           bootloader ? static_cast<unsigned long>(blInfo[1]) : 0ul);
    return !state.confirmed;
}

} // namespace

void gm_slots_poll(bool ready) {
    if (finished)
        return;
    if (!reported) {
        reported = true;
        if (!report()) {
            finished = true;
            return;
        }
    }
    if (millis() < CONFIRM_AFTER_MS || !ready)
        return;
    finished = true; // one attempt per boot; a failed one is tried again at the next boot
    volatile uint32_t *word = const_cast<volatile uint32_t *>(ownHeader() + gs::H_CONFIRMED);
    if (gs::isSet(*word))
        return;
    const uint32_t errors = programWord(word, gs::CONFIRM_VALUE);
    if (errors == 0u && *word == gs::CONFIRM_VALUE)
        gm_log('I', "slots", "slot %c confirmed after %lu s", SLOT_NAME, millis() / 1000ul);
    else
        gm_log('E', "slots", "slot %c: confirm failed, FLASH_SR errors 0x%08lx, word 0x%08lx", SLOT_NAME,
               static_cast<unsigned long>(errors), static_cast<unsigned long>(*word));
}

namespace {

// The image CRC with the CRC unit, as the bootloader computes it (crc32Image()): about 64,000 words for the larger slot, a few
// milliseconds. Only this code uses the unit in the application.
uint32_t flashCrc(uint32_t address, uint32_t size) {
    RCC->AHB1ENR |= RCC_AHB1ENR_CRCEN;
    (void)RCC->AHB1ENR;
    const uint32_t *image = reinterpret_cast<const uint32_t *>(address);
    CRC->CR = CRC_CR_RESET;
    const uint32_t whole = size / 4u;
    for (uint32_t i = 0; i < whole; ++i)
        CRC->DR = image[i];
    const uint32_t rest = size % 4u;
    if (rest != 0u) {
        const uint8_t *bytes = reinterpret_cast<const uint8_t *>(image + whole);
        uint32_t word = gs::ERASED;
        for (uint32_t i = 0; i < rest; ++i)
            word = (word & ~(0xFFu << (8u * i))) | (static_cast<uint32_t>(bytes[i]) << (8u * i));
        CRC->DR = word;
    }
    return CRC->DR;
}

// Valid as the bootloader judges it (boot_main.cpp, slotValid()): header, vector table, image CRC.
bool slotValid(uint8_t slot) {
    const uint32_t *header = reinterpret_cast<const uint32_t *>(gs::SLOT_BASE[slot]);
    if (gs::checkHeader(header, slot) != gs::HeaderCheck::Ok)
        return false;
    const uint32_t size = header[gs::H_SIZE];
    const uint32_t *table = reinterpret_cast<const uint32_t *>(gs::vectorTableAddress(slot));
    return gs::vectorTableFits(slot, size, table[0], table[1]) &&
           flashCrc(gs::vectorTableAddress(slot), size) == header[gs::H_IMAGE_CRC];
}

} // namespace

size_t gm_slots_info(uint8_t *out, size_t cap) {
    gm_uart_ota::InfoAnswer answer;
    answer.who = gm_uart_ota::WHO_APPLICATION;
    answer.running = GM_STM32_SLOT;
    answer.free = gs::otherSlot(GM_STM32_SLOT);
    answer.bootloaderVersion = gs::bootloaderVersion(reinterpret_cast<const uint32_t *>(gs::BL_INFO_ADDRESS));
    for (uint8_t slot = 0; slot < gs::SLOT_COUNT; ++slot) {
        const uint32_t *header = reinterpret_cast<const uint32_t *>(gs::SLOT_BASE[slot]);
        answer.slots[slot] = gs::slotInfo(header, gs::slotState(header, slotValid(slot)));
    }
    return gm_uart_ota::encodeInfo(answer, out, cap);
}

void gm_slots_enter_bootloader() {
    __disable_irq(); // nothing may switch an output on again between here and the bootloader's first instructions
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    (void)RCC->APB1ENR;
    PWR->CR |= PWR_CR_DBP;
    (void)PWR->CR;
    RTC->BKP17R = gs::MODE_ENTER_UPDATE; // 13.8: read by the bootloader's decide(), which then waits for the module
    __DSB();
    NVIC_SystemReset();
}

#endif // GM_PLATFORM_STM32 && GM_STM32_SLOTS
