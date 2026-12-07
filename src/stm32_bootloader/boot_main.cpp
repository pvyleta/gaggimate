// SQ-02 bootloader, stage 1 (STM32-PORT.md 13.4 and 13.8): runs from SRAM after the start-up code (boot_start.cpp). It hands
// the reset cause to the application, checks both slots, runs decide() and writes its flag words, then starts a slot.
// Stage 1 has no receiver: where decide() says to wait for the module, it waits with the outputs off.
//
// No Arduino, no HAL, no interrupts: CMSIS registers only. The chip stays on its 16 MHz internal clock (HSI) throughout, as
// the application expects to find it.
#include <gm_slots_logic.h>
#include <stdint.h>
#include <stm32f4xx.h>

using namespace gm_slots;

static_assert(RESET_IWDG == RCC_CSR_IWDGRSTF, "gm_slots::RESET_IWDG is not RCC_CSR's IWDGRSTF");
static_assert(RESET_FLAGS == (RCC_CSR_BORRSTF | RCC_CSR_PINRSTF | RCC_CSR_PORRSTF | RCC_CSR_SFTRSTF | RCC_CSR_IWDGRSTF |
                              RCC_CSR_WWDGRSTF | RCC_CSR_LPWRRSTF),
              "gm_slots::RESET_FLAGS are not RCC_CSR's reset flags");

// The bootloader info words at the end of sector 0 (gm_slots::BL_INFO_ADDRESS, bootloader.ld).
extern "C" __attribute__((section(".bl_info"), used)) const uint32_t g_bootloader_info[4] = {BL_INFO_MAGIC, BL_VERSION,
                                                                                            ~BL_INFO_MAGIC, 0u};

namespace {

constexpr uint32_t HSI_HZ = 16000000u;
constexpr uint32_t UPDATE_GIVE_UP_MS = 30000u; // 13.7: without a valid frame for 30 s, start the first candidate
constexpr uint32_t UNLOCK_KEY1 = 0x45670123u;
constexpr uint32_t UNLOCK_KEY2 = 0xCDEF89ABu;
constexpr uint32_t FLASH_ERRORS =
    FLASH_SR_OPERR | FLASH_SR_WRPERR | FLASH_SR_PGAERR | FLASH_SR_PGPERR | FLASH_SR_PGSERR | FLASH_SR_RDERR;

const uint32_t *headerOf(uint8_t slot) { return reinterpret_cast<const uint32_t *>(SLOT_BASE[slot]); }

void watchdogReload() { IWDG->KR = 0xAAAAu; }

// The image CRC with the CRC unit: the image's words as they sit in flash, the last one padded with 0xFF (crc32Image()).
uint32_t imageCrc(uint8_t slot, uint32_t size) {
    const uint32_t *image = reinterpret_cast<const uint32_t *>(vectorTableAddress(slot));
    CRC->CR = CRC_CR_RESET;
    const uint32_t whole = size / 4u;
    for (uint32_t i = 0; i < whole; ++i)
        CRC->DR = image[i];
    const uint32_t rest = size % 4u;
    if (rest != 0u) {
        const uint8_t *bytes = reinterpret_cast<const uint8_t *>(image + whole);
        uint32_t word = ERASED;
        for (uint32_t i = 0; i < rest; ++i)
            word = (word & ~(0xFFu << (8u * i))) | (static_cast<uint32_t>(bytes[i]) << (8u * i));
        CRC->DR = word;
    }
    return CRC->DR;
}

bool slotValid(uint8_t slot) {
    const uint32_t *header = headerOf(slot);
    if (checkHeader(header, slot) != HeaderCheck::Ok)
        return false;
    const uint32_t size = header[H_SIZE];
    const uint32_t *table = reinterpret_cast<const uint32_t *>(vectorTableAddress(slot));
    if (!vectorTableFits(slot, size, table[0], table[1]))
        return false;
    return imageCrc(slot, size) == header[H_IMAGE_CRC];
}

// One flag word, 32 bits at a time (PSIZE x32, 2.7 to 3.6 V). A word that is already set is left alone: whatever it holds,
// it counts as set (13.3). The chip waits on the flash for 16 to 100 us; this code runs from SRAM and does not mind.
void programWord(uint32_t address, uint32_t value) {
    volatile uint32_t *word = reinterpret_cast<volatile uint32_t *>(address);
    if (*word != ERASED)
        return;
    while ((FLASH->SR & FLASH_SR_BSY) != 0u) {
    }
    FLASH->SR = FLASH_SR_EOP | FLASH_ERRORS; // write 1 to clear what an earlier write left
    if ((FLASH->CR & FLASH_CR_LOCK) != 0u) {
        FLASH->KEYR = UNLOCK_KEY1;
        FLASH->KEYR = UNLOCK_KEY2;
    }
    FLASH->CR = (FLASH->CR & ~(FLASH_CR_PSIZE | FLASH_CR_SER | FLASH_CR_MER)) | FLASH_CR_PSIZE_1 | FLASH_CR_PG;
    *word = value;
    __DSB();
    while ((FLASH->SR & FLASH_SR_BSY) != 0u) {
    }
    FLASH->CR &= ~FLASH_CR_PG;
    FLASH->CR |= FLASH_CR_LOCK;
    // An error leaves the word erased or torn. Either way decide() reads it correctly at the next reset (13.10).
}

void applyWrites(const Decision &d) {
    for (uint8_t i = 0; i < d.writeCount; ++i)
        programWord(SLOT_BASE[d.writes[i].slot] + 4u * d.writes[i].word, d.writes[i].value);
}

void setWatchdog(uint32_t prescaler, uint32_t reload) {
    IWDG->KR = 0x5555u;
    IWDG->PR = prescaler;
    IWDG->RLR = reload;
    for (uint32_t i = 0; (IWDG->SR & (IWDG_SR_PVU | IWDG_SR_RVU)) != 0u && i < 200000u; ++i) {
    }
    IWDG->KR = 0xAAAAu;
}

// 13.4, "to start a slot". The application's start-up code expects a chip as a reset leaves it, apart from the outputs, which
// stay driven off, and the watchdog, which STM32duino's IWatchdog.begin() takes over (13.1).
__attribute__((noreturn)) void startSlot(uint8_t slot) {
    RTC->BKP17R = MODE_NONE; // the mode word back to empty: a watchdog reset from here on is the application's
    PWR->CR &= ~PWR_CR_DBP;
    RCC->APB1ENR &= ~RCC_APB1ENR_PWREN;

    setWatchdog(6u, 0xFFFu); // the longest: 22 s with the fastest LSI, 62 s with the slowest

    RCC->AHB1RSTR |= RCC_AHB1RSTR_CRCRST;
    RCC->AHB1RSTR &= ~RCC_AHB1RSTR_CRCRST;
    RCC->AHB1ENR &= ~RCC_AHB1ENR_CRCEN;
    SysTick->CTRL = 0u;
    SysTick->LOAD = 0u;
    SysTick->VAL = 0u;
    for (uint32_t i = 0; i < sizeof(NVIC->ICER) / sizeof(NVIC->ICER[0]); ++i) {
        NVIC->ICER[i] = 0xFFFFFFFFu;
        NVIC->ICPR[i] = 0xFFFFFFFFu;
    }
    // PRIMASK stays clear: STM32duino's HAL_Delay() needs the SysTick interrupt before the scheduler runs.

    const uint32_t table = vectorTableAddress(slot);
    SCB->VTOR = table;
    __DSB();
    __ISB();
    const uint32_t stackPointer = reinterpret_cast<const uint32_t *>(table)[0];
    const uint32_t resetHandler = reinterpret_cast<const uint32_t *>(table)[1];
    __asm volatile("msr msp, %0\n\tbx %1\n" : : "r"(stackPointer), "r"(resetHandler) : "memory");
    __builtin_unreachable();
}

// SysTick at the HSI, polled: one tick per millisecond. Only for the update wait, not precise.
void startMilliseconds() {
    SysTick->LOAD = HSI_HZ / 1000u - 1u;
    SysTick->VAL = 0u;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;
}
bool millisecondPassed() { return (SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk) != 0u; }

} // namespace

extern "C" __attribute__((noreturn)) void bootloader_main() {
    // 13.8: the reset cause to BKP18R and its complement to BKP19R for the application's post-mortem, then the flags cleared,
    // so the next reset shows only its own cause. The mode word says "in bootloader" until a slot starts.
    const uint32_t resetFlags = RCC->CSR & RESET_FLAGS;
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    (void)RCC->APB1ENR;
    PWR->CR |= PWR_CR_DBP;
    (void)PWR->CR;
    const uint32_t mode = RTC->BKP17R;
    RTC->BKP18R = resetFlags;
    RTC->BKP19R = ~resetFlags;
    RCC->CSR |= RCC_CSR_RMVF;
    RTC->BKP17R = MODE_IN_BOOTLOADER;

    RCC->AHB1ENR |= RCC_AHB1ENR_CRCEN;
    (void)RCC->AHB1ENR;
    SlotState states[SLOT_COUNT];
    for (uint8_t slot = 0; slot < SLOT_COUNT; ++slot)
        states[slot] = slotState(headerOf(slot), slotValid(slot));
    watchdogReload();

    Decision d = decide(states, mode, resetFlags);
    applyWrites(d);
    if (d.action == Action::Start)
        startSlot(d.slot);

    if (d.updateRequested) {
        // Stage 2 receives the update here. Stage 1 has no receiver, so it waits the 30 s a silent module would get, then
        // starts the first candidate as decide() picks it without the request.
        startMilliseconds();
        for (uint32_t ms = 0; ms < UPDATE_GIVE_UP_MS;) {
            watchdogReload();
            if (millisecondPassed())
                ++ms;
        }
        d = decide(states, MODE_NONE, resetFlags);
        applyWrites(d);
        if (d.action == Action::Start)
            startSlot(d.slot);
    }

    // No slot to start: wait for the module with the outputs off, with no time limit (13.4). Only the ST-Link (stage 1) or the
    // module (stage 2) can end this.
    for (;;)
        watchdogReload();
}
