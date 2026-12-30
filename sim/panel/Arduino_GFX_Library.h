// Fork (#629): the wide display's panel for the simulator. fork/wide/WideDriver.cpp is built against this in place of
// Arduino_GFX, so that the simulator runs the display's own driver: its slides, its sheet and its row under the finger.
// What the driver writes lands in the simulator's window (SdlDriver::panelWrite), at the pace of the real panel.
#pragma once

#include <Arduino.h>
#include <cstdint>

constexpr int8_t GFX_NOT_DEFINED = -1;
constexpr uint16_t BLACK = 0x0000;
constexpr uint8_t RM67162_SLPOUT = 0x11;
constexpr uint8_t RM67162_DISPON = 0x29;
constexpr uint8_t RM67162_BRIGHTNESS = 0x51;
constexpr uint32_t RM67162_SLPOUT_DELAY = 0; // the stand-in is awake at once

class Arduino_DataBus {
  public:
    virtual ~Arduino_DataBus() = default;
    void beginWrite() {}
    void endWrite() {}
    void writeC8D8(uint8_t, uint8_t) {}
    void sendCommand(uint8_t) {}
};

class Arduino_ESP32QSPI : public Arduino_DataBus {
  public:
    Arduino_ESP32QSPI(int8_t, int8_t, int8_t, int8_t, int8_t, int8_t) {}
};

class Arduino_ESP32SPI : public Arduino_DataBus {
  public:
    Arduino_ESP32SPI(int8_t, int8_t, int8_t, int8_t, int8_t) {}
};

class Arduino_TFT {
  public:
    Arduino_TFT(Arduino_DataBus *bus, int8_t, uint8_t) : _bus(bus) {}
    virtual ~Arduino_TFT() = default;
    bool begin(int32_t speed = 0);
    void fillScreen(uint16_t color);
    void draw16bitRGBBitmap(int16_t x, int16_t y, const uint16_t *pixels, int16_t w, int16_t h);
    void startWrite() {}
    void writeAddrWindow(int16_t x, int16_t y, uint16_t w, uint16_t h);
    void writePixels(const uint16_t *pixels, uint32_t count); // fills the window row by row, as the panel does
    void endWrite();

  protected:
    virtual void tftInit() {}
    Arduino_DataBus *_bus;

  private:
    int16_t _x = 0, _y = 0, _w = 0, _h = 0; // the window
    uint32_t _at = 0;                       // pixels written into it
};

class Arduino_RM67162 : public Arduino_TFT {
  public:
    using Arduino_TFT::Arduino_TFT;
};
