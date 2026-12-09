// STM32 port: the controller's log and serial console over J1, for the module to serve on Wi-Fi (SQ-03). What it does and why:
// docs/fork/side-quests/SQ-03-controller-log-over-wifi.md section 3. Wire format: lib/NanoPbComm/src/uart/UartLog.h. The ring:
// gm_remote_log_logic.h.
//
// Two rules keep it out of the control loops' way:
// - Putting a line in never waits: a bounded copy into the ring under BASEPRI (gm_remote_log_append), from whatever task or
//   interrupt logged it.
// - Sending never waits either: the server's pump task (priority 1, every 15 ms or sooner) sends at most one frame per
//   TEXT_INTERVAL_MS, and only when USART2's transmit buffer has room for all of it. Uart::write() would otherwise spin until
//   the buffer drained (STM32 core, Serial.cpp).
#if defined(GM_PLATFORM_STM32) && defined(GM_REMOTE_LOG)

#include <Arduino.h>
#include <GaggiMateServer.h>
#include <gm_remote_log.h>
#include <gm_remote_log_logic.h>
#include <uart/UartFraming.h>
#include <uart/UartLog.h>

namespace {

namespace wire = gm_uart_log;

// 4 KB holds the boot lines until the module subscribes (the link comes up a few seconds after boot) and about 0.8 s of the
// fastest sending rate.
constexpr size_t kRingBytes = 4096;
gm_remote_log::LineRing<kRingBytes> ring; // under BASEPRI (taskENTER_CRITICAL_FROM_ISR) in every access

constexpr size_t kFrameBytes = wire::TEXT_HEADER_LEN + wire::MAX_TEXT;
// The whole frame on the wire: channel byte, payload and CRC, COBS-encoded, plus the 0x00 delimiter.
constexpr size_t kWireBytes = gm_uart::cobsMaxEncodedLen(1 + kFrameBytes + 2) + 1;
static_assert(kWireBytes < SERIAL_TX_BUFFER_SIZE, "a log frame must fit USART2's transmit buffer");

UartTransport *uart = nullptr;
HardwareSerial *port = nullptr;
QueueHandle_t console = nullptr; // CONSOLE characters, pump task to loop task
std::atomic<bool> subscribed{false};

// Pump task only.
uint8_t frame[kFrameBytes];
uint16_t sequence = 0;
unsigned long lastTextMs = 0;

void onChannel(const uint8_t *data, size_t length) {
    if (length == 0)
        return;
    switch (data[0]) {
    case wire::MSG_SUBSCRIBE:
        subscribed.store(true, std::memory_order_relaxed);
        break;
    case wire::MSG_CONSOLE:
        for (size_t i = 1; i < length && i <= wire::MAX_CONSOLE; ++i) {
            const char c = static_cast<char>(data[i]);
            xQueueSend(console, &c, 0); // full: the rest is dropped, as keys typed faster than the loop reads them would be
        }
        break;
    default:
        break; // TEXT goes the other way; anything else is from a newer module
    }
}

// On the pump task, after every pass of the UART loop.
void sendStep() {
    if (!uart->isConnected()) {
        subscribed.store(false, std::memory_order_relaxed); // the module subscribes again when the link is back
        return;
    }
    if (!subscribed.load(std::memory_order_relaxed))
        return;
    const unsigned long now = millis();
    if (now - lastTextMs < wire::TEXT_INTERVAL_MS)
        return;
    if (port->availableForWrite() < static_cast<int>(kWireBytes))
        return; // the protocol's frames have the buffer: next pass

    char text[wire::MAX_TEXT];
    UBaseType_t saved = taskENTER_CRITICAL_FROM_ISR();
    const size_t length = ring.take(text, sizeof(text));
    const uint32_t lost = ring.lost();
    taskEXIT_CRITICAL_FROM_ISR(saved);
    if (length == 0)
        return;

    const size_t frameLength = wire::encodeText(frame, sizeof(frame), sequence, lost, text, length);
    uart->sendOn(UartTransport::CHANNEL_LOG, frame, frameLength); // false only if the link was muted meanwhile: lines gone
    ++sequence;                                                    // the module counts a gap either way
    lastTextMs = now;
}

} // namespace

void gm_remote_log_append(const char *line, size_t length) {
    const UBaseType_t saved = taskENTER_CRITICAL_FROM_ISR();
    ring.push(line, length);
    taskEXIT_CRITICAL_FROM_ISR(saved);
}

bool gm_remote_log_subscribed() { return subscribed.load(std::memory_order_relaxed); }

bool gm_remote_console_read(char &c) { return console != nullptr && xQueueReceive(console, &c, 0) == pdTRUE; }

void gm_remote_log_attach(GaggiMateServer &server) {
    uart = server.uartTransport();
    port = server.uartPort();
    if (uart == nullptr || port == nullptr)
        return; // no wired link: the log stays on USB only
    console = xQueueCreate(wire::MAX_CONSOLE, sizeof(char));
    if (console == nullptr)
        return;
    uart->onChannelData(UartTransport::CHANNEL_LOG, onChannel);
    server.onPumpPass(sendStep);
}

#endif // GM_PLATFORM_STM32 && GM_REMOTE_LOG
