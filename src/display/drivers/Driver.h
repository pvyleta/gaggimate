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
enum class FrameChange : uint8_t { Fade, SlideLeft, SlideRight, SlideUp, SlideDown };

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

#define GM_DRIVER_SLIDES_STRIP 1 // Driver has slideStrip(), for a UI that must also build with a Driver.h without it

// A row wider than the screen, drawn once into a picture, that the finger slides sideways.
struct StripSlide {
    const uint16_t *pixels = nullptr; // the whole row as LVGL draws it; row r starts at r * stride
    int16_t width = 0;                // of the picture
    int16_t height = 0;               // the same as area.h
    int16_t stride = 0;               // pixels per row of the picture
    FrameArea area{};                 // where it shows
    int16_t start = 0;                // the picture's column at area.x as the drag begins
    int16_t column = 0;               // it settles on a multiple of this
    int16_t last = 0;                 // the furthest it may settle, a multiple of column
};

#define GM_DRIVER_PUSHES_PIXELS 1 // the same for pushPixels()
#define GM_DRIVER_PULLS_SHEET 1   // the same for pullSheet(), slideSheet() and DefaultUI::onSwipe()'s stillTop

// A sheet that the finger pulls down over what shows, or pushes back up. Row r of either picture starts at r * stride.
struct SheetPull {
    // The open sheet as LVGL draws it, as big as area. Null for a pullSheet() that closes it: what shows there now, with
    // the screen's width as the stride.
    const uint16_t *sheet = nullptr;
    const uint16_t *under = nullptr; // what it covers, as big as area
    int16_t stride = 0;              // pixels per row of both pictures
    FrameArea area{};                // where the open sheet sits
    bool opening = true;             // it starts closed and comes down; false: it starts open and goes up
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
#ifndef GAGGIMATE_HEADLESS // a build without a screen carries none of this
    virtual bool canFollowFinger() const { return false; }
    // In the first moments of a touch, reading it again soon matters more than keeping the values on the screen current.
    virtual bool fingerJustLanded() const { return false; }
    virtual DragResult dragResult() const { return DragResult::Settled; }
    virtual bool canSlideStrip() const { return false; }
    // Called with the finger down. Blocks until it has lifted and the row has settled, and returns the column at area.x then.
    virtual int16_t slideStrip(const StripSlide &slide) { return slide.start; }
    virtual bool canPullSheet() const { return false; }
    // Called with the finger down. Blocks until it has lifted and the sheet has settled, and returns whether it is open then.
    // LVGL's frame then holds what the panel shows, so the caller need not have the area drawn again.
    virtual bool pullSheet(const SheetPull &pull) { return pull.opening; }
    virtual bool canSlideSheet() const { return false; }
    // Slides the sheet all the way down (opening) or up, with no finger. Blocks until it is there. LVGL's frame then holds
    // what the panel shows, as after pullSheet().
    virtual void slideSheet(const SheetPull &pull) {}
    virtual bool canPushPixels() const { return false; }
    // Shows a picture at once, outside LVGL's drawing. Row r starts at r * stride, in LVGL's byte order. The area must
    // lie on the screen, with even positions and sizes. Call it from LVGL's task, never while LVGL draws; the picture
    // may be reused once it returns.
    virtual void pushPixels(const FrameArea &area, const uint16_t *pixels, int16_t stride) {}
#endif
};

#endif // DRIVER_H
