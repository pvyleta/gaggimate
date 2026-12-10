#ifndef NANOPBCOMM_UART_LOG_H
#define NANOPBCOMM_UART_LOG_H

#include <cstddef>
#include <cstdint>

// The controller's log and serial console over UartTransport::CHANNEL_LOG (SQ-03; built with -DGM_REMOTE_LOG on both ends).
// Pure, so test/fork/test_remote_log runs it on the host. The first payload byte is the message type; integers are little-endian.
//
//   SUBSCRIBE [0x01]                                  display -> controller: send me your log until the link drops
//   TEXT      [0x02][seq u16][lost u32][text...]       controller -> display: whole lines ending in CR LF, at most MAX_TEXT
//   CONSOLE   [0x03][chars...]                        display -> controller: up to MAX_CONSOLE characters for the serial
//                                                     command handler, as if typed on the USB port
//
// seq counts TEXT frames from 0 at each controller boot (wrapping), so the display can see a lost frame. lost counts the
// log lines the controller's ring overwrote before they could be sent, since boot.
//
// The controller sends TEXT only after a SUBSCRIBE, so a display without this feature never receives one. A controller
// without it drops each SUBSCRIBE with one "unknown channel" warning on its own log.
namespace gm_uart_log {

enum Type : uint8_t {
    MSG_SUBSCRIBE = 0x01,
    MSG_TEXT = 0x02,
    MSG_CONSOLE = 0x03,
};

constexpr size_t TEXT_HEADER_LEN = 1 + 2 + 4;
constexpr size_t MAX_TEXT = 240;
constexpr size_t MAX_CONSOLE = 32;
// The display renews its subscription this often, in case the controller restarted without the link timing out.
constexpr unsigned long SUBSCRIBE_INTERVAL_MS = 10000;
// The controller sends at most one TEXT frame this often: MAX_TEXT / 50 ms = 4.8 KB/s, about a tenth of the link at 460800.
constexpr unsigned long TEXT_INTERVAL_MS = 50;

// Build a TEXT frame in `out`; returns its length, or 0 if `length` exceeds MAX_TEXT or `cap` is too small.
inline size_t encodeText(uint8_t *out, size_t cap, uint16_t seq, uint32_t lost, const char *text, size_t length) {
    if (length > MAX_TEXT || cap < TEXT_HEADER_LEN + length)
        return 0;
    out[0] = MSG_TEXT;
    out[1] = static_cast<uint8_t>(seq & 0xFF);
    out[2] = static_cast<uint8_t>(seq >> 8);
    for (int i = 0; i < 4; i++)
        out[3 + i] = static_cast<uint8_t>(lost >> (8 * i));
    for (size_t i = 0; i < length; i++)
        out[TEXT_HEADER_LEN + i] = static_cast<uint8_t>(text[i]);
    return TEXT_HEADER_LEN + length;
}

struct Text {
    uint16_t seq;
    uint32_t lost;
    const char *text;
    size_t length;
};

// Parse a TEXT frame; false if it is not one or is malformed.
inline bool decodeText(const uint8_t *data, size_t length, Text &out) {
    if (data == nullptr || length < TEXT_HEADER_LEN || data[0] != MSG_TEXT || length - TEXT_HEADER_LEN > MAX_TEXT)
        return false;
    out.seq = static_cast<uint16_t>(data[1] | (data[2] << 8));
    out.lost = 0;
    for (int i = 0; i < 4; i++)
        out.lost |= static_cast<uint32_t>(data[3 + i]) << (8 * i);
    out.text = reinterpret_cast<const char *>(data + TEXT_HEADER_LEN);
    out.length = length - TEXT_HEADER_LEN;
    return true;
}

// The display's view of one controller session: how many TEXT frames went missing in the sequence, and how many more lines
// the controller reports lost. reset() at every new subscription (the controller may have restarted: seq and lost from 0).
class TextTracker {
  public:
    struct Change {
        uint16_t framesMissed; // TEXT frames between the previous one and this one that never arrived
        uint32_t linesLost;    // lines the controller lost since the previous frame (its counter went up by this much)
    };

    void reset() { _started = false; }

    Change onText(uint16_t seq, uint32_t lost) {
        Change change{0, 0};
        if (_started) {
            change.framesMissed = static_cast<uint16_t>(seq - _nextSeq);
            // A counter that went down means the controller restarted without a link drop seen here: count from its new value.
            change.linesLost = lost >= _lost ? lost - _lost : lost;
        } else {
            change.linesLost = lost;
            _started = true;
        }
        _nextSeq = static_cast<uint16_t>(seq + 1);
        _lost = lost;
        return change;
    }

  private:
    bool _started = false;
    uint16_t _nextSeq = 0;
    uint32_t _lost = 0;
};

} // namespace gm_uart_log

#endif // NANOPBCOMM_UART_LOG_H
