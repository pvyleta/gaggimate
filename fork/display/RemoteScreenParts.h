#pragma once

// The parts of the remote screen (RemoteScreen.h) that need neither LVGL nor a web server, so that the host tests can
// include them: the finger a test puts on the panel, the header of the picture and the escaping of a text.

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>

namespace remote_screen {

// A finger that a test puts on the panel: down at (x0, y0), moving in a straight line to (x1, y1) in `ms`, then up.
// The driver asks at() in place of its touch chip, from any of its tasks; start() comes from the web server's task.
class RemoteTouch {
  public:
    static constexpr uint32_t LONGEST_MS = 5000; // a longer one is a mistake, and would hold the panel from the user
    static constexpr uint32_t TAP_MS = 80;
    static constexpr uint32_t SWIPE_MS = 250;

    void start(int x0, int y0, int x1, int y1, uint32_t ms, uint32_t now) {
        const std::lock_guard<std::mutex> hold(_lock);
        _x0 = x0;
        _y0 = y0;
        _x1 = x1;
        _y1 = y1;
        if (ms == 0)
            ms = x0 == x1 && y0 == y1 ? TAP_MS : SWIPE_MS;
        _ms = ms > LONGEST_MS ? LONGEST_MS : ms;
        _since = now;
        _down = true;
    }

    // Where the finger is at `now`; false once it is up. Wrap-safe: `now` is a millisecond counter.
    bool at(uint32_t now, int16_t *x, int16_t *y) {
        const std::lock_guard<std::mutex> hold(_lock);
        if (!_down)
            return false;
        // A `now` read before start() can get here after it: that is no time passed, not a wrap.
        const uint32_t elapsed = static_cast<int32_t>(now - _since) < 0 ? 0 : now - _since;
        if (elapsed >= _ms) {
            _down = false;
            return false;
        }
        *x = static_cast<int16_t>(_x0 + (_x1 - _x0) * static_cast<int32_t>(elapsed) / static_cast<int32_t>(_ms));
        *y = static_cast<int16_t>(_y0 + (_y1 - _y0) * static_cast<int32_t>(elapsed) / static_cast<int32_t>(_ms));
        return true;
    }

  private:
    std::mutex _lock;
    int _x0 = 0;
    int _y0 = 0;
    int _x1 = 0;
    int _y1 = 0;
    uint32_t _ms = 0;
    uint32_t _since = 0;
    bool _down = false;
};

// A picture as a BMP of 16-bit pixels (5-6-5), rows from the top: the header, then `height` rows of bmpStride() bytes.
constexpr size_t BMP_HEADER = 14 + 40 + 12;

inline size_t bmpStride(int width) { return (static_cast<size_t>(width) * 2 + 3) & ~static_cast<size_t>(3); }

inline size_t bmpSize(int width, int height) { return BMP_HEADER + bmpStride(width) * static_cast<size_t>(height); }

inline void bmpHeader(uint8_t *out, int width, int height) {
    const auto put16 = [&out](uint16_t v) {
        *out++ = static_cast<uint8_t>(v);
        *out++ = static_cast<uint8_t>(v >> 8);
    };
    const auto put32 = [&put16](uint32_t v) {
        put16(static_cast<uint16_t>(v));
        put16(static_cast<uint16_t>(v >> 16));
    };
    const auto pixels = static_cast<uint32_t>(bmpStride(width) * static_cast<size_t>(height));
    put16(0x4D42); // "BM"
    put32(static_cast<uint32_t>(BMP_HEADER) + pixels);
    put32(0);
    put32(static_cast<uint32_t>(BMP_HEADER));
    put32(40); // BITMAPINFOHEADER
    put32(static_cast<uint32_t>(width));
    put32(static_cast<uint32_t>(-height)); // negative: the first row is the top one
    put16(1);
    put16(16);
    put32(3); // BI_BITFIELDS: the three masks follow
    put32(pixels);
    put32(2835); // 72 dpi
    put32(2835);
    put32(0);
    put32(0);
    put32(0xF800);
    put32(0x07E0);
    put32(0x001F);
}

// `text` as the inside of a JSON string. The screens' texts are UTF-8 and go through as they are.
inline void jsonEscape(std::string &out, const char *text) {
    static const char DIGITS[] = "0123456789abcdef";
    for (; text != nullptr && *text != '\0'; ++text) {
        const auto c = static_cast<unsigned char>(*text);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += static_cast<char>(c);
        } else if (c == '\n') {
            out += "\\n";
        } else if (c < 0x20) {
            out += "\\u00";
            out += DIGITS[c >> 4];
            out += DIGITS[c & 15];
        } else {
            out += static_cast<char>(c);
        }
    }
}

} // namespace remote_screen
