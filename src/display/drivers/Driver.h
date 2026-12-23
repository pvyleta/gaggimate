#ifndef DRIVER_H
#define DRIVER_H

#include <cstddef>
#include <cstdint>

// Pins of a wired controller link, from the display's point of view.
struct UartConf {
    uint8_t txPin;
    uint8_t rxPin;
};

// How a new screen replaces the old one. The slides name the way the picture moves.
enum class FrameChange : uint8_t { Fade, SlideLeft, SlideRight, SlideUp };

// A part of the picture; every value is even, as some panels need.
struct FrameArea {
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;
};

struct FrameAnimation {
    FrameChange change = FrameChange::Fade;
    bool followFinger = false; // the new picture moves with the finger until it lifts, and dragResult() says how that ended
    const FrameArea *areas = nullptr; // the parts that move, each within itself; the whole picture without any
    size_t areaCount = 0;
};

// Where a drag that brings in a new screen ended: on the new one, or let go too early and back on the old one.
enum class DragResult : uint8_t { Pending, Settled, Back };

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
    virtual void animateNextFrame(const FrameAnimation &animation) {}
    virtual bool canFollowFinger() const { return false; }
    // In the first moments of a touch, reading it again soon matters more than keeping the values on the screen current.
    virtual bool fingerJustLanded() const { return false; }
    virtual DragResult dragResult() const { return DragResult::Settled; }
};

#endif // DRIVER_H
