// The bootloader's update mode (firmware-update.md 7.4 and 7.7), run when the application asked for an update (BKP17R
// "enter update") or when no slot can start. It speaks the module's UART update protocol on J1 (USART2, PA2/PA3), writes the
// image into the free slot (gm_boot_receiver_logic.h) and never switches an output on: they stay driven off from the start-up
// code's first instructions (boot_start.cpp). It ends in a reset, never in a jump: 100 ms after an install, an activation, an
// ABORT or a failed check, so the answer leaves first; or after 30 s without an update request, if a slot could start
// (keepalives do not count, so a module that is there but does not update does not keep the machine stopped, 7.7). With no
// slot that can start it waits for good. The next boot's decide() then starts the newest valid slot.
//
// Everything here runs from SRAM (bootloader.ld), so the link stays up while an erase stalls the flash: the wait for the
// flash polls the UART and sends keepalives (7.5 step 5). Received bytes arrive by DMA in a ring, so none are lost while the
// CPU waits. No interrupts: SysTick, the UART and the DMA are polled.
#include "boot_hw.h"
#include <gm_boot_link_logic.h>
#include <gm_boot_receiver_logic.h>
#include <stddef.h>
#include <stdint.h>
#include <stm32f4xx.h>

using namespace gm_slots;

namespace {

namespace gl = gm_boot_link;
namespace ota = gm_uart_ota;

constexpr uint32_t HSI_HZ = 16000000u;
constexpr uint32_t HSE_HZ = 25000000u; // the BlackPill's crystal (L-139)
constexpr uint32_t BAUD = 460800u;
static_assert(BAUD == gm_uart::DEFAULT_BAUD, "the link's baud rate is part of the frozen path (firmware-update.md 10)");
constexpr uint32_t GIVE_UP_MS = 30000u; // 7.7: counted from the last update request
constexpr uint32_t LEAVE_DELAY_MS = 100u;
constexpr uint32_t RX_RING_BYTES = 4096u; // 89 ms of a full wire at 460800 baud
static_assert((RX_RING_BYTES & (RX_RING_BYTES - 1u)) == 0u, "the ring index wraps with a mask");
constexpr uint32_t UNLOCK_KEY1 = 0x45670123u;
constexpr uint32_t UNLOCK_KEY2 = 0xCDEF89ABu;
constexpr uint32_t FLASH_ERRORS =
    FLASH_SR_OPERR | FLASH_SR_WRPERR | FLASH_SR_PGAERR | FLASH_SR_PGPERR | FLASH_SR_PGSERR | FLASH_SR_RDERR;
constexpr uint32_t DMA_STREAM5_FLAGS =
    DMA_HIFCR_CTCIF5 | DMA_HIFCR_CHTIF5 | DMA_HIFCR_CTEIF5 | DMA_HIFCR_CDMEIF5 | DMA_HIFCR_CFEIF5;
constexpr uint32_t USART2_DMA_CHANNEL = 4u; // DMA1 stream 5, channel 4: USART2_RX (RM0383, DMA1 request mapping)

volatile uint8_t g_rxRing[RX_RING_BYTES];
uint32_t g_rxRead;
uint32_t g_clockHz;
uint32_t g_ms;
uint32_t g_ticks;
uint32_t g_lastTick;
uint32_t g_lastRequestMs;
uint8_t g_request[ota::DATA_HEADER_LEN + ota::CHUNK_SIZE];
uint8_t g_answer[ota::INFO_RESPONSE_LEN];
uint8_t g_stage[gl::CHANNEL_LEN + ota::INFO_RESPONSE_LEN + gl::CRC_LEN];
uint8_t g_frame[gm_uart::cobsMaxEncodedLen(sizeof(g_stage)) + 1];

// ---- Clock and time ------------------------------------------------------------------------------------------------------

// Section 2: the HSI can be 8 % slow or 4.5 % fast next to a boiler, too loose for 460800 baud, so the update mode runs
// from the 25 MHz crystal: 25 MHz / 460800 = 54.25, so BRR 54 gives 462,963 baud, 0.47 % fast. 25 MHz needs no flash
// wait state (DS10314: up to 30 MHz at 2.7 to 3.6 V), and the AHB and APB prescalers stay at 1, as the reset left them.
// If the crystal does not start, the HSI goes on: BRR 35 gives 457,143 baud, 0.8 % slow, fine at room temperature.
uint32_t clockFromCrystal() {
    RCC->CR |= RCC_CR_HSEON;
    for (uint32_t i = 0; i < 500000u; ++i) {
        if ((RCC->CR & RCC_CR_HSERDY) == 0u)
            continue;
        RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW) | RCC_CFGR_SW_HSE;
        for (uint32_t j = 0; j < 100000u; ++j)
            if ((RCC->CFGR & RCC_CFGR_SWS) == RCC_CFGR_SWS_HSE)
                return HSE_HZ;
        break;
    }
    RCC->CFGR &= ~RCC_CFGR_SW;
    RCC->CR &= ~RCC_CR_HSEON;
    return HSI_HZ;
}

// SysTick free-running at the core clock, polled. Every loop here calls milliseconds() well within the 0.67 s the 24-bit
// counter takes to wrap at 25 MHz.
void startMilliseconds() {
    SysTick->LOAD = 0xFFFFFFu;
    SysTick->VAL = 0u;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;
    g_lastTick = SysTick->VAL;
}

uint32_t milliseconds() {
    const uint32_t tick = SysTick->VAL;
    g_ticks += (g_lastTick - tick) & 0xFFFFFFu; // it counts down
    g_lastTick = tick;
    const uint32_t perMs = g_clockHz / 1000u;
    g_ms += g_ticks / perMs;
    g_ticks %= perMs;
    return g_ms;
}

// ---- USART2 on J1 --------------------------------------------------------------------------------------------------------

void startRxDma() {
    DMA1_Stream5->CR = 0u;
    for (uint32_t i = 0; i < 10000u && (DMA1_Stream5->CR & DMA_SxCR_EN) != 0u; ++i) {
    }
    DMA1->HIFCR = DMA_STREAM5_FLAGS;
    DMA1_Stream5->PAR = reinterpret_cast<uint32_t>(&USART2->DR);
    DMA1_Stream5->M0AR = reinterpret_cast<uint32_t>(g_rxRing);
    DMA1_Stream5->NDTR = RX_RING_BYTES;
    DMA1_Stream5->FCR = 0u; // direct mode
    // Peripheral to memory, bytes, memory increment, circular.
    DMA1_Stream5->CR = (USART2_DMA_CHANNEL << DMA_SxCR_CHSEL_Pos) | DMA_SxCR_MINC | DMA_SxCR_CIRC | DMA_SxCR_EN;
    g_rxRead = 0u;
}

void startUart() {
    RCC->APB1ENR |= RCC_APB1ENR_USART2EN;
    RCC->AHB1ENR |= RCC_AHB1ENR_DMA1EN;
    (void)RCC->AHB1ENR;
    // PA2 TX and PA3 RX as alternate function 7 (USART2). RX gets a pull-up, so an unplugged J1 reads as an idle line.
    GPIOA->AFR[0] = (GPIOA->AFR[0] & ~((0xFu << 8) | (0xFu << 12))) | (7u << 8) | (7u << 12);
    GPIOA->OSPEEDR = (GPIOA->OSPEEDR & ~((3u << 4) | (3u << 6))) | (1u << 4); // TX at medium speed
    GPIOA->PUPDR = (GPIOA->PUPDR & ~((3u << 4) | (3u << 6))) | (1u << 6);
    GPIOA->MODER = (GPIOA->MODER & ~((3u << 4) | (3u << 6))) | (2u << 4) | (2u << 6);

    USART2->CR1 = 0u;
    USART2->CR2 = 0u;                             // 1 stop bit
    USART2->BRR = (g_clockHz + BAUD / 2u) / BAUD; // oversampling by 16: BRR = clock / baud (8N1, as SERIAL_8N1)
    USART2->CR3 = USART_CR3_DMAR;
    startRxDma();
    USART2->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE;
}

// The next received byte, or -1. A DMA stream stopped by an error is started again; what it held is lost, and the frame's
// CRC drops it.
int uartRead() {
    if ((DMA1_Stream5->CR & DMA_SxCR_EN) == 0u)
        startRxDma();
    uint32_t write = RX_RING_BYTES - DMA1_Stream5->NDTR;
    if (write >= RX_RING_BYTES)
        write = 0u;
    if (g_rxRead == write)
        return -1;
    const uint8_t byte = g_rxRing[g_rxRead];
    g_rxRead = (g_rxRead + 1u) & (RX_RING_BYTES - 1u);
    return byte;
}

void uartWrite(const uint8_t *data, size_t length) {
    for (size_t i = 0; i < length; ++i) {
        while ((USART2->SR & USART_SR_TXE) == 0u) {
        }
        USART2->DR = data[i];
    }
}

void uartFlush() {
    for (uint32_t i = 0; i < 1000000u && (USART2->SR & USART_SR_TC) == 0u; ++i) {
    }
}

// ---- The link and the receiver --------------------------------------------------------------------------------------------

struct DeviceFlash;
// Static storage, so the DeviceFlash calls into poll() reach it without a pointer to a local.
gl::Link g_link;

void poll(gm_boot_receiver::Receiver<DeviceFlash> *receiver);

void unlockFlash() {
    while ((FLASH->SR & FLASH_SR_BSY) != 0u) {
    }
    FLASH->SR = FLASH_SR_EOP | FLASH_ERRORS; // write 1 to clear what an earlier operation left
    if ((FLASH->CR & FLASH_CR_LOCK) != 0u) {
        FLASH->KEYR = UNLOCK_KEY1;
        FLASH->KEYR = UNLOCK_KEY2;
    }
}

struct DeviceFlash {
    const uint8_t *map(uint32_t address) const { return reinterpret_cast<const uint8_t *>(address); }

    // One sector, 32-bit parallelism. A 128 KB sector takes 1 s, 2 s at most (section 2); meanwhile the link stays up.
    bool eraseSector(uint8_t sector) {
        unlockFlash();
        FLASH->CR = (FLASH->CR & ~(FLASH_CR_PSIZE | FLASH_CR_SNB | FLASH_CR_MER | FLASH_CR_PG)) | FLASH_CR_PSIZE_1 |
                    FLASH_CR_SER | (static_cast<uint32_t>(sector) << FLASH_CR_SNB_Pos);
        FLASH->CR |= FLASH_CR_STRT;
        __DSB();
        while ((FLASH->SR & FLASH_SR_BSY) != 0u)
            poll(nullptr);
        const uint32_t errors = FLASH->SR & FLASH_ERRORS;
        FLASH->CR &= ~(FLASH_CR_SER | FLASH_CR_SNB);
        FLASH->CR |= FLASH_CR_LOCK;
        if (errors != 0u)
            return false;
        for (uint32_t address = SECTOR_BASE[sector]; address < SECTOR_BASE[sector + 1]; address += 4u)
            if (*reinterpret_cast<const volatile uint32_t *>(address) != ERASED)
                return false;
        return true;
    }

    // Word by word, 16 to 100 us each (section 2), then read back. An erased value is left as the erase made it.
    bool programWords(uint32_t address, const uint32_t *words, uint32_t count) {
        unlockFlash();
        FLASH->CR = (FLASH->CR & ~(FLASH_CR_PSIZE | FLASH_CR_SNB | FLASH_CR_SER | FLASH_CR_MER)) | FLASH_CR_PSIZE_1 | FLASH_CR_PG;
        uint32_t errors = 0u;
        for (uint32_t i = 0; i < count && errors == 0u; ++i) {
            if (words[i] == ERASED)
                continue;
            *reinterpret_cast<volatile uint32_t *>(address + 4u * i) = words[i];
            __DSB();
            while ((FLASH->SR & FLASH_SR_BSY) != 0u) {
            }
            errors = FLASH->SR & FLASH_ERRORS;
        }
        FLASH->CR &= ~FLASH_CR_PG;
        FLASH->CR |= FLASH_CR_LOCK;
        if (errors != 0u)
            return false;
        for (uint32_t i = 0; i < count; ++i)
            if (*reinterpret_cast<const volatile uint32_t *>(address + 4u * i) != words[i])
                return false;
        return true;
    }

    uint32_t imageCrc(uint32_t address, uint32_t size) { return boot::flashCrc(address, size); }

    void service() { poll(nullptr); }
};

void sendFrame(const uint8_t *data, size_t length) {
    const size_t encoded = gl::encodeFrame(gl::CHANNEL_OTA, data, length, g_stage, sizeof(g_stage), g_frame, sizeof(g_frame));
    uartWrite(g_frame, encoded);
}

void sendKeepalive(uint8_t flags) {
    uint8_t frame[8];
    const size_t length = gl::encodeKeepalive(flags, frame, sizeof(frame));
    uartWrite(frame, length);
}

// Drains what the DMA received and answers the requests in it. Without a `receiver` (an erase or a check under way) a request
// is dropped: the sender retransmits after 1.5 s and gets the answer to its first copy meanwhile (7.5 step 3). Each request is
// copied out of the link's buffer first, because the receiver keeps the link alive (poll(nullptr)) while it works.
void poll(gm_boot_receiver::Receiver<DeviceFlash> *receiver) {
    boot::watchdogReload();
    uint32_t now = milliseconds();
    for (int byte = uartRead(); byte >= 0; byte = uartRead()) {
        if (!g_link.receive(static_cast<uint8_t>(byte), now) || receiver == nullptr)
            continue;
        const size_t length = g_link.payloadLength();
        if (length > sizeof(g_request))
            continue;
        for (size_t i = 0; i < length; ++i)
            g_request[i] = g_link.payload()[i];
        g_lastRequestMs = now;
        const size_t answer = receiver->handle(g_request, length, g_answer, sizeof(g_answer));
        if (answer > 0)
            sendFrame(g_answer, answer);
        now = milliseconds();
    }
    uint8_t flags = 0;
    if (g_link.keepaliveDue(now, flags))
        sendKeepalive(flags);
}

} // namespace

void boot::runUpdate(const SlotState states[SLOT_COUNT]) {
    g_clockHz = clockFromCrystal();
    startMilliseconds();
    startUart();

    DeviceFlash flash;
    g_link.begin(milliseconds());
    gm_boot_receiver::Receiver<DeviceFlash> receiver(flash, states, BL_VERSION);

    const bool canLeave = decide(states, MODE_NONE, 0).action == Action::Start;
    g_lastRequestMs = milliseconds();
    bool leaving = false;
    uint32_t leaveAt = 0;
    for (;;) {
        poll(&receiver);
        const uint32_t now = milliseconds();
        if (!leaving && receiver.after() == gm_boot_receiver::After::Reset) {
            leaving = true;
            leaveAt = now;
        }
        if (leaving ? now - leaveAt >= LEAVE_DELAY_MS : canLeave && now - g_lastRequestMs >= GIVE_UP_MS) {
            uartFlush(); // the last answer leaves the wire first
            NVIC_SystemReset();
        }
    }
}
