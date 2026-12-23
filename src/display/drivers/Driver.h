#ifndef DRIVER_H
#define DRIVER_H

#include <cstdint>

// Pins of a wired controller link, from the display's point of view.
struct UartConf {
    uint8_t txPin;
    uint8_t rxPin;
};

// How a new screen replaces the old one. The slides name the way the picture moves.
enum class FrameChange : uint8_t { Fade, SlideLeft, SlideRight, SlideUp };

class Driver {
  public:
    virtual ~Driver() = default;

    virtual bool isCompatible();
    virtual void init();
    virtual void setBrightness(int brightness);
    virtual bool supportsSDCard();
    virtual bool installSDCard();
    // Boards wired straight to the controller PCB report their UART pins here.
    virtual bool supportsUART() { return false; }
    virtual UartConf getUARTConf() { return {}; }
    // Called before LVGL draws the changed screen: a driver that can animates from what the panel shows to the next frame.
    virtual void animateNextFrame(FrameChange change) {}
};

#endif // DRIVER_H
