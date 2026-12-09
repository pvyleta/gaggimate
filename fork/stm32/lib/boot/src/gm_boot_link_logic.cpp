// The out-of-line parts of gm_boot_link_logic.h: the receive and keepalive state of the bootloader's end of the J1 link, and
// the frames it sends. Pure, like the header: the bootloader and test/fork/test_boot_link and test/fork/test_frozen_link compile
// the same code.
#include "gm_boot_link_logic.h"

namespace gm_boot_link {

void Link::begin(uint32_t now) {
    rawLength_ = 0;
    overflow_ = false;
    payloadLength_ = 0;
    hearing_ = peerHears_ = connected_ = keepaliveDue_ = sentAny_ = false;
    lastRx_ = lastKeepalive_ = now;
    started_ = now;
    dropped_ = 0;
}

bool Link::receive(uint8_t byte, uint32_t now) {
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

bool Link::keepaliveDue(uint32_t now, uint8_t &flags) {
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

size_t encodeKeepalive(uint8_t flags, uint8_t *out, size_t cap) {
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

size_t encodeFrame(uint8_t channel, const uint8_t *data, size_t length, uint8_t *stage, size_t stageCap, uint8_t *out,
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
