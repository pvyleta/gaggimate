#pragma once
// The bootloader's end of the J1 link (fork/docs/STM32-PORT.md 13.6): just enough of UartTransport
// (lib/NanoPbComm/src/uart/UartTransport.cpp) for the module's sender. Same frames (COBS, CRC-16, a channel byte; UartFraming.h)
// and same keepalive handshake: the module counts the link as up only with keepalives in both directions, and checks that
// before BEGIN (SQ-02 F3). Frames on channels other than the OTA channel are dropped: the bootloader has no protocol session.
// Unlike UartTransport, it listens for FIRST_LISTEN_MS before its first keepalive. Right after the application resets into the
// bootloader the module is still sending keepalives; hearing one first makes the bootloader's first keepalive carry the
// "hears you" flag. A keepalive without it would make the module drop the link and stop the machine's session mid-update.
// Pure, no device headers; the link's state machine and the frame encoders are in gm_boot_link_logic.cpp. Host test:
// test/fork/test_boot_link.
#include <stddef.h>
#include <stdint.h>
#include <uart/UartFraming.h>

namespace gm_boot_link {

// UartTransport's values. The channel numbers and the framing are part of the frozen path (13.11).
inline constexpr uint8_t CHANNEL_OTA = 1;
inline constexpr size_t MAX_DATAGRAM = 1040;
inline constexpr size_t CHANNEL_LEN = 1;
inline constexpr size_t CRC_LEN = 2;
inline constexpr size_t DECODE_CAP = CHANNEL_LEN + MAX_DATAGRAM + CRC_LEN;
inline constexpr size_t ENCODED_CAP = gm_uart::cobsMaxEncodedLen(DECODE_CAP) + 4;
inline constexpr uint32_t KEEPALIVE_INTERVAL_MS = 250;
inline constexpr uint32_t KEEPALIVE_SEARCH_INTERVAL_MS = 50;
inline constexpr uint32_t LINK_TIMEOUT_MS = 1000;
inline constexpr uint8_t KEEPALIVE_HEARS_PEER = 0x01;
// Longer than the module's keepalive interval while the link is up (250 ms), so a module that is there is heard first.
inline constexpr uint32_t FIRST_LISTEN_MS = 300;

class Link {
  public:
    void begin(uint32_t now);

    // One received byte. True when it ended a valid frame on the OTA channel; payload() and payloadLength() hold that
    // frame's data until the next call.
    bool receive(uint8_t byte, uint32_t now);

    const uint8_t *payload() const { return decoded_ + CHANNEL_LEN; }
    size_t payloadLength() const { return payloadLength_; }

    // Whether to send a keepalive now. If so, `flags` is its one byte (KEEPALIVE_HEARS_PEER while frames arrive).
    bool keepaliveDue(uint32_t now, uint8_t &flags);

    bool connected() const { return connected_; }
    bool hearing() const { return hearing_; }
    uint32_t dropped() const { return dropped_; }

  private:
    uint8_t raw_[ENCODED_CAP] = {};
    size_t rawLength_ = 0;
    bool overflow_ = false;
    uint8_t decoded_[DECODE_CAP] = {};
    size_t payloadLength_ = 0;
    bool hearing_ = false;
    bool peerHears_ = false;
    bool connected_ = false;
    bool keepaliveDue_ = false;
    bool sentAny_ = false;
    uint32_t lastRx_ = 0;
    uint32_t lastKeepalive_ = 0;
    uint32_t started_ = 0;
    uint32_t dropped_ = 0;
};

// A keepalive frame, delimiter included: COBS(flags, CRC-16). Returns its length, or 0 if `cap` is too small.
size_t encodeKeepalive(uint8_t flags, uint8_t *out, size_t cap);

// A frame on `channel`, delimiter included: COBS(channel, data, CRC-16), as UartTransport::writeFrame() builds it. `stage`
// needs room for the body (CHANNEL_LEN + length + CRC_LEN), `out` for its encoding plus the delimiter. Returns the length, or
// 0 if either is too small.
size_t encodeFrame(uint8_t channel, const uint8_t *data, size_t length, uint8_t *stage, size_t stageCap, uint8_t *out,
                   size_t outCap);

} // namespace gm_boot_link
