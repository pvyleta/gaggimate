#pragma once

#include "TouchGuard.h"
#include <atomic>
#include <display/drivers/Driver.h>
#include <display/drivers/common/Display.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <lvgl.h>

class Arduino_DataBus;
class Arduino_TFT;

// The LilyGo T-Display-S3 AMOLED 1.91" (ADR 47): a 536 x 240 RM67162 panel and a CST816 touch controller. The pins are
// from LilyGo's LilyGo-AMOLED-Series library (src/LilyGo_AMOLED.h).
class WideDriver : public Driver, public Display {
  public:
    bool isCompatible() override { return true; } // the env is for this board alone
    void init() override;
    void setBrightness(int brightness) override; // 0 to 16, as the settings have it
    bool supportsSDCard() override { return false; }
    bool installSDCard() override { return false; }
    bool supportsUART() override { return true; }
    UartConf getUARTConf() override;
    void animateNextFrame(const FrameAnimation &next) override;
    bool canFollowFinger() const override { return true; }
    bool fingerJustLanded() const override;
    DragResult dragResult() const override { return drag; }
    bool canSlideStrip() const override { return true; }
    int16_t slideStrip(const StripSlide &slide) override;
    bool canPullSheet() const override { return true; }
    bool pullSheet(const SheetPull &pull) override;
    bool canSlideSheet() const override { return true; }
    void slideSheet(const SheetPull &pull) override;
    bool canPushPixels() const override { return true; }
    void pushPixels(const FrameArea &area, const uint16_t *pixels, int16_t stride) override;

    uint16_t width() override { return WIDTH; }
    uint16_t height() override { return HEIGHT; }
    void pushColors(uint16_t x, uint16_t y, uint16_t width, uint16_t height, uint16_t *data) override;
    uint8_t getPoint(int16_t *x, int16_t *y, uint8_t count) override;
    bool supportsDirectMode() override { return true; } // whole frames: the panel takes only even-aligned windows

    static WideDriver *getInstance();

  private:
    void logMemory();
    static constexpr int WIDTH = 536;
    static constexpr int HEIGHT = 240;
    static constexpr int ROWS_AT_ONCE = 8; // even, as the panel wants

    WideDriver() = default;
    uint8_t readTouch(int16_t *x, int16_t *y);
    uint8_t readChip(int16_t *x, int16_t *y);
    void pushPart(const uint16_t *frame, const lv_area_t &part);
    void playChange(uint16_t *next);
    float followFinger(const uint16_t *next);
    void beginDrag();
    bool readDrag();
    bool lifted() const;
    bool fingerLands();
    template <typename Show> void followUntilLifted(Show show, uint32_t since);
    void startWatching();
    void stopWatching();
    static void watchTask(void *arg);
    template <typename Show> void ease(float from, float to, uint32_t duration, Show show);
    bool settles(float share, float from) const;
    void pushSheet(const SheetPull &pull, int open);
    static uint16_t *frameAt(const FrameArea &area);
    void settleSheet(const SheetPull &pull, float from, float to, uint32_t duration);
    void pushStrip(const StripSlide &slide, int x);
    bool slidesVertically() const;
    void trackTouch(int16_t x, int16_t y);
    int fingerTravel() const;
    float dragged() const;
    void pushMixed(const uint16_t *old, const uint16_t *next, float progress);
    void pushArea(const uint16_t *old, const uint16_t *next, const FrameArea &area, float progress);

    Arduino_DataBus *bus = nullptr;
    Arduino_TFT *panel = nullptr;
    bool touchAwake = false;

    uint16_t rows[WIDTH * ROWS_AT_ONCE] = {}; // in internal RAM, which is faster than the frames' PSRAM
    uint16_t *previousFrame = nullptr;        // what the panel shows, kept while LVGL draws the next frame over it
    FrameAnimation animation;
    bool changePending = false;
    DragResult drag = DragResult::Settled;
    int16_t touchStartX = 0;
    int16_t touchStartY = 0;
    uint32_t touchStartAt = 0;
    int16_t touchX = 0;
    int16_t touchY = 0;
    uint32_t touchedAt = 0;
    bool touching = false;
    TouchGuard guard;

    float dragSpeed = 0.0f; // px/ms, in the direction of the change
    bool dragRead = false;  // the finger was still down after the drag began
    bool abandoned = false; // the finger never lifted, so the drag goes back
    TouchRelease release;
    bool owesRelease = false; // a drag has ended and LVGL has not been told
    std::atomic<bool> watch{false};
    bool watching = false; // the watcher has the touch chip
    TaskHandle_t watcher = nullptr;
    SemaphoreHandle_t watcherDone = nullptr;
    uint32_t memoryLoggedAt = 0;
};
