#pragma once
// SQ-02 stage 2 (STM32-PORT.md 13.6): the bootloader's end of the J1 link. It speaks just enough of UartTransport
// (lib/NanoPbComm/src/uart/UartTransport.cpp) for the module's sender: the same frames (COBS, CRC-16, a channel byte, from
// UartFraming.h) and the same keepalive handshake, because the module counts the link as up only with keepalives in both
// directions and checks that before BEGIN (SQ-02 F3). Frames on every channel but the OTA channel are dropped: the bootloader
// has no protocol session and no log. Pure, no device headers: test/test_boot_link.
//
// One addition to UartTransport's rules: before its first keepalive the bootloader listens for FIRST_LISTEN_MS. When the
// application has just reset into the bootloader, the module is still sending keepalives every 250 ms; hearing one first
// means the bootloader's first keepalive already says it hears the module, so the module never sees a keepalive without that
// flag and does not drop the link (and stop the machine's session) for the length of the update.
#include "../../../../lib/NanoPbComm/src/uart/UartFraming.h"
#include <stddef.h>
#include <stdint.h>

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
    void begin(uint32_t now) {
        rawLength_ = 0;
        overflow_ = false;
        payloadLength_ = 0;
        hearing_ = peerHears_ = connected_ = keepaliveDue_ = sentAny_ = false;
        lastRx_ = lastKeepalive_ = now;
        started_ = now;
        dropped_ = 0;
    }

    // One received byte. True when it ended a valid frame on the OTA channel; payload() and payloadLength() hold that
    // frame's data until the next call.
    bool receive(uint8_t byte, uint32_t now) {
        if (byte != 0x00) {
            if (rawLength_ < sizeof(raw_))
                raw_[rawLength_++] = byte;
            else
                overflow_ = true; // too big for any frame: dropped at its delimiter, as UartTransport does
            return false;
        }
        const size_t length = rawLength_;
        const bool overflow = overflow_;
        rawLength_ = 0;
        overflow_ = false;
        if (overflow || length == 0)
            return false;
        const size_t decoded = gm_uart::cobsDecode(raw_, length, decoded_, sizeof(decoded_));
        if (decoded < CRC_LEN) {
            ++dropped_;
            return false;
        }
        const size_t body = decoded - CRC_LEN;
        const uint16_t received = static_cast<uint16_t>(decoded_[body] | decoded_[body + 1] << 8);
        if (received != gm_uart::crc16(decoded_, body)) {
            ++dropped_;
            return false;
        }
        lastRx_ = now;
        if (!hearing_) {
            hearing_ = true;
            keepaliveDue_ = true; // answer a newly heard peer at once
        }
        const bool keepalive = body <= CHANNEL_LEN;
        peerHears_ = !keepalive || body == 0 || (decoded_[0] & KEEPALIVE_HEARS_PEER) != 0;
        connected_ = peerHears_;
        if (keepalive || decoded_[0] != CHANNEL_OTA)
            return false;
        payloadLength_ = body - CHANNEL_LEN;
        return true;
    }

    const uint8_t *payload() const { return decoded_ + CHANNEL_LEN; }
    size_t payloadLength() const { return payloadLength_; }

    // Whether to send a keepalive now. If so, `flags` is its one byte (KEEPALIVE_HEARS_PEER while frames arrive).
    bool keepaliveDue(uint32_t now, uint8_t &flags) {
        if (hearing_ && now - lastRx_ > LINK_TIMEOUT_MS)
            hearing_ = peerHears_ = connected_ = false;
        if (!sentAny_ && !keepaliveDue_ && now - started_ < FIRST_LISTEN_MS)
            return false;
        const uint32_t interval = connected_ ? KEEPALIVE_INTERVAL_MS : KEEPALIVE_SEARCH_INTERVAL_MS;
        if (sentAny_ && !keepaliveDue_ && now - lastKeepalive_ < interval)
            return false;
        keepaliveDue_ = false;
        sentAny_ = true;
        lastKeepalive_ = now;
        flags = hearing_ ? KEEPALIVE_HEARS_PEER : 0;
        return true;
    }

    bool connected() const { return connected_; }
    bool hearing() const { return hearing_; }
    uint32_t dropped() const { return dropped_; }

  private:
    uint8_t raw_[ENCODED_CAP];
    size_t rawLength_ = 0;
    bool overflow_ = false;
    uint8_t decoded_[DECODE_CAP];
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
inline size_t encodeKeepalive(uint8_t flags, uint8_t *out, size_t cap) {
    uint8_t body[1 + CRC_LEN] = {flags, 0, 0};
    const uint16_t crc = gm_uart::crc16(body, 1);
    body[1] = static_cast<uint8_t>(crc & 0xFF);
    body[2] = static_cast<uint8_t>(crc >> 8);
    if (cap < gm_uart::cobsMaxEncodedLen(sizeof(body)) + 1)
        return 0;
    size_t length = gm_uart::cobsEncode(body, sizeof(body), out);
    out[length++] = 0x00;
    return length;
}

// A frame on `channel`, delimiter included: COBS(channel, data, CRC-16), as UartTransport::writeFrame() builds it. `stage`
// needs room for the body (CHANNEL_LEN + length + CRC_LEN), `out` for its encoding plus the delimiter. Returns the length, or
// 0 if either is too small.
inline size_t encodeFrame(uint8_t channel, const uint8_t *data, size_t length, uint8_t *stage, size_t stageCap, uint8_t *out,
                          size_t outCap) {
    const size_t body = CHANNEL_LEN + length;
    if (length > MAX_DATAGRAM || stageCap < body + CRC_LEN || outCap < gm_uart::cobsMaxEncodedLen(body + CRC_LEN) + 1)
        return 0;
    stage[0] = channel;
    for (size_t i = 0; i < length; ++i)
        stage[CHANNEL_LEN + i] = data[i];
    const uint16_t crc = gm_uart::crc16(stage, body);
    stage[body] = static_cast<uint8_t>(crc & 0xFF);
    stage[body + 1] = static_cast<uint8_t>(crc >> 8);
    size_t encoded = gm_uart::cobsEncode(stage, body + CRC_LEN, out);
    out[encoded++] = 0x00;
    return encoded;
}

} // namespace gm_boot_link
