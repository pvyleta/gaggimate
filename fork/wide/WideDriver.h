#pragma once

#include <display/drivers/Driver.h>
#include <display/drivers/common/Display.h>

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
    void animateNextFrame(FrameChange change, bool followFinger) override;
    bool canFollowFinger() const override { return true; }
    DragResult dragResult() const override { return drag; }

    uint16_t width() override { return 536; }
    uint16_t height() override { return 240; }
    void pushColors(uint16_t x, uint16_t y, uint16_t width, uint16_t height, uint16_t *data) override;
    uint8_t getPoint(int16_t *x, int16_t *y, uint8_t count) override;
    bool supportsDirectMode() override { return true; } // whole frames: the panel takes only even-aligned windows

    static WideDriver *getInstance();

  private:
    WideDriver() = default;
    uint8_t readTouch(int16_t *x, int16_t *y);
    void playChange(uint16_t *next);
    float followFinger(const uint16_t *next);
    void pushMixed(const uint16_t *next, float progress);

    Arduino_DataBus *bus = nullptr;
    Arduino_TFT *panel = nullptr;
    bool touchAwake = false;

    uint16_t *previousFrame = nullptr; // what the panel shows, kept while LVGL draws the next frame over it
    FrameChange change = FrameChange::Fade;
    bool changePending = false;
    bool following = false;
    DragResult drag = DragResult::Settled;
    int16_t touchStartX = 0;
    int16_t touchStartY = 0;
    bool touching = false;
};
