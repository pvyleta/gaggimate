// Fork (#629): what the wide display's driver writes to its panel, shown in the simulator's window.
#ifdef GM_SIM_WIDE_PANEL

#include "Arduino_GFX_Library.h"
#include <SdlDriver.h>
#include <algorithm>

namespace {
// The real panel takes a whole frame in about 16 ms (WideDriver::pushColors). The stand-in takes as long, so that a slide
// draws as many steps as on the display and a touch is read as often.
constexpr uint32_t FRAME_PIXELS = 536 * 240;
constexpr uint32_t FRAME_US = 16000;
uint32_t owedUs = 0;

void spend(uint32_t pixels) {
    owedUs += static_cast<uint32_t>(static_cast<uint64_t>(pixels) * FRAME_US / FRAME_PIXELS);
    if (owedUs >= 1000) {
        delay(owedUs / 1000);
        owedUs %= 1000;
    }
}
} // namespace

bool Arduino_TFT::begin(int32_t) {
    SdlDriver::getInstance()->openWindow();
    tftInit();
    return true;
}

void Arduino_TFT::fillScreen(uint16_t color) { SdlDriver::getInstance()->panelFill(color); }

void Arduino_TFT::draw16bitRGBBitmap(int16_t x, int16_t y, const uint16_t *pixels, int16_t w, int16_t h) {
    SdlDriver::getInstance()->panelWrite(x, y, w, h, pixels);
    spend(static_cast<uint32_t>(w) * h);
    SdlDriver::getInstance()->panelShow();
}

void Arduino_TFT::writeAddrWindow(int16_t x, int16_t y, uint16_t w, uint16_t h) {
    _x = x;
    _y = y;
    _w = static_cast<int16_t>(w);
    _h = static_cast<int16_t>(h);
    _at = 0;
}

void Arduino_TFT::writePixels(const uint16_t *pixels, uint32_t count) {
    // The driver writes whole rows of its window.
    const uint32_t rows = _w > 0 ? count / static_cast<uint32_t>(_w) : 0;
    const uint32_t row = _w > 0 ? _at / static_cast<uint32_t>(_w) : 0;
    const uint32_t fit = std::min<uint32_t>(rows, row < static_cast<uint32_t>(_h) ? static_cast<uint32_t>(_h) - row : 0);
    if (fit > 0)
        SdlDriver::getInstance()->panelWrite(_x, static_cast<int16_t>(_y + row), _w, static_cast<int16_t>(fit), pixels);
    _at += count;
    spend(count);
}

void Arduino_TFT::endWrite() { SdlDriver::getInstance()->panelShow(); }

#endif
