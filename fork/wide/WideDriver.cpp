#include "WideDriver.h"

#include <Arduino_GFX_Library.h>
#include <Wire.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <display/drivers/common/LV_Helper.h>
#include <esp_log.h>

namespace {
constexpr const char *TAG = "WideDriver";

constexpr int8_t PIN_D0 = 18; // MOSI on the Plus
constexpr int8_t PIN_D1 = 7;  // DC on the Plus
constexpr int8_t PIN_D2 = 48;
constexpr int8_t PIN_D3 = 5;
constexpr int8_t PIN_SCK = 47;
constexpr int8_t PIN_CS = 6;
constexpr int8_t PIN_RST = 17;
constexpr int8_t PIN_POWER = 38;
constexpr int8_t PIN_SDA = 3;
constexpr int8_t PIN_SCL = 2;

constexpr uint8_t TOUCH_ADDRESS = 0x15;
constexpr uint8_t TOUCH_REG_FINGERS = 0x02;
constexpr uint8_t TOUCH_REG_AUTO_SLEEP_OFF = 0xFE;
constexpr uint8_t RTC_ADDRESS = 0x51; // only the Plus has a clock chip

constexpr uint32_t SLIDE_MS = 240;
constexpr uint32_t FADE_MS = 180;
constexpr int DRAG_STARTS_PX = 35; // LVGL waits for 50, which feels late when the screen follows the finger
constexpr uint32_t TOUCH_READ_MS = 10;
constexpr int RELEASED_READS = 3;
constexpr float FLICK_PX_PER_MS = 0.3f; // let go at this speed, a drag goes on where it was heading
constexpr float SETTLES_FROM = 0.4f;    // let go slower, it settles from this far in
constexpr int ROWS_AT_ONCE = 8;         // even, as the panel wants

// a to b in 32 steps, all three colours of an RGB565 pixel at once
inline uint16_t blend(uint32_t a, uint32_t b, uint32_t step) {
    constexpr uint32_t MASK = 0x07E0F81F;
    a = (a | a << 16) & MASK;
    b = (b | b << 16) & MASK;
    const uint32_t mixed = ((a * (32 - step) + b * step) >> 5) & MASK;
    return static_cast<uint16_t>(mixed | mixed >> 16);
}

bool answers(uint8_t address) {
    Wire.beginTransmission(address);
    return Wire.endTransmission() == 0;
}

// The Plus wires the same panel to plain SPI, which needs LilyGo's own start-up sequence.
class SpiPanel : public Arduino_RM67162 {
  public:
    using Arduino_RM67162::Arduino_RM67162;

  protected:
    void tftInit() override {
        pinMode(PIN_RST, OUTPUT);
        digitalWrite(PIN_RST, HIGH);
        delay(200);
        digitalWrite(PIN_RST, LOW);
        delay(300);
        digitalWrite(PIN_RST, HIGH);
        delay(200);
        static const uint8_t INIT[][2] = {{0xFE, 0x04}, {0x6A, 0x00}, {0xFE, 0x05}, {0xFE, 0x07}, {0x07, 0x4F}, {0xFE, 0x01},
                                          {0x2A, 0x02}, {0x2B, 0x73}, {0xFE, 0x0A}, {0x29, 0x10}, {0xFE, 0x00}, {0x51, 0xAF},
                                          {0x53, 0x20}, {0x35, 0x00}, {0x3A, 0x75}, {0xC4, 0x80}};
        _bus->beginWrite();
        for (const auto &c : INIT)
            _bus->writeC8D8(c[0], c[1]);
        _bus->endWrite();
        _bus->sendCommand(RM67162_SLPOUT);
        delay(RM67162_SLPOUT_DELAY);
        _bus->sendCommand(RM67162_DISPON);
        delay(RM67162_SLPOUT_DELAY);
    }
};
} // namespace

WideDriver *WideDriver::getInstance() {
    static WideDriver instance;
    return &instance;
}

void WideDriver::init() {
    pinMode(PIN_POWER, OUTPUT);
    digitalWrite(PIN_POWER, HIGH);
    delay(50);

    Wire.begin(PIN_SDA, PIN_SCL);
    const bool plus = answers(RTC_ADDRESS);
    ESP_LOGI(TAG, "1.91\" %s, touch %s", plus ? "Plus (SPI)" : "(QSPI)", answers(TOUCH_ADDRESS) ? "found" : "silent or asleep");

    if (plus) {
        bus = new Arduino_ESP32SPI(PIN_D1, PIN_CS, PIN_SCK, PIN_D0, GFX_NOT_DEFINED);
        panel = new SpiPanel(bus, PIN_RST, 1);
    } else {
        bus = new Arduino_ESP32QSPI(PIN_CS, PIN_SCK, PIN_D0, PIN_D1, PIN_D2, PIN_D3);
        panel = new Arduino_RM67162(bus, PIN_RST, 1);
    }
    if (!panel->begin(plus ? 40000000 : 75000000))
        ESP_LOGE(TAG, "The panel did not start");
    if (!plus) {
        // The panel's drive voltages, from LilyGo's start-up sequence
        static const uint8_t VOLTAGES[][2] = {{0xFE, 0x05}, {0x05, 0x05}, {0xFE, 0x01}, {0x73, 0x25}, {0xFE, 0x00}};
        bus->beginWrite();
        for (const auto &c : VOLTAGES)
            bus->writeC8D8(c[0], c[1]);
        bus->endWrite();
    }
    panel->fillScreen(BLACK);

    beginLvglHelper(*this);
    lv_indev_drv_t *touch = lv_indev_get_next(nullptr)->driver;
    touch->gesture_limit = DRAG_STARTS_PX;
    touch->gesture_min_velocity = 0; // counted per read, so at this rate a slow drag would never start
    lv_timer_set_period(touch->read_timer, TOUCH_READ_MS);
}

void WideDriver::setBrightness(int brightness) {
    bus->beginWrite();
    bus->writeC8D8(RM67162_BRIGHTNESS, std::min(std::max(brightness, 0) * 16, 255));
    bus->endWrite();
}

void WideDriver::pushColors(uint16_t x, uint16_t y, uint16_t width, uint16_t height, uint16_t *data) {
    if (changePending) {
        changePending = false;
        playChange(data);
    }
    panel->draw16bitRGBBitmap(x, y, data, width, height);
}

void WideDriver::animateNextFrame(FrameChange next, bool followFinger) {
    drag = DragResult::Settled;
    const size_t bytes = sizeof(uint16_t) * width() * height();
    if (previousFrame == nullptr)
        previousFrame = static_cast<uint16_t *>(ps_malloc(bytes));
    if (previousFrame == nullptr)
        return;
    // In direct mode LVGL's one buffer holds the whole picture.
    memcpy(previousFrame, lv_disp_get_default()->driver->draw_buf->buf1, bytes);
    change = next;
    following = followFinger;
    if (following)
        drag = DragResult::Pending;
    changePending = true;
    lv_obj_invalidate(lv_scr_act()); // one area, so that the next flush has the whole new picture
}

// Blocks the UI task until the change is done, so LVGL sees no touches in between.
void WideDriver::playChange(uint16_t *next) {
    const float from = following ? followFinger(next) : 0.0f; // sets drag
    const bool back = following && drag == DragResult::Back;
    const float to = back ? 0.0f : 1.0f;
    const auto duration =
        static_cast<uint32_t>((change == FrameChange::Fade ? FADE_MS : SLIDE_MS) * std::max(fabsf(to - from), 0.3f));
    const uint32_t start = millis();
    uint32_t frames = 0;
    for (uint32_t t = 0; t < duration; t = millis() - start) {
        const float left = 1.0f - static_cast<float>(t) / duration;
        pushMixed(next, to + (from - to) * left * left * left); // fast at first, then easing out
        frames++;
    }
    if (back) // LVGL goes on from the old picture
        memcpy(next, previousFrame, sizeof(uint16_t) * width() * height());
#ifdef GM_WIDE_TOUCH_LOG
    ESP_LOGI(TAG, "%s%s: %u frames in %u ms", change == FrameChange::Fade ? "fade" : "slide", back ? " back" : "",
             (unsigned)frames, (unsigned)(millis() - start));
#endif
}

// Moves the new picture with the finger until it lifts. Returns how far in it is then, 0 to 1, and sets drag. A finger that
// lifted while LVGL drew the picture was a quick swipe, which settles.
float WideDriver::followFinger(const uint16_t *next) {
    const bool vertical = change == FrameChange::SlideUp;
    const float size = vertical ? height() : width();
    const float direction = change == FrameChange::SlideRight ? 1.0f : -1.0f;
    float shown = 0.0f;
    float wanted = 0.0f;
    float speed = 0.0f; // px/ms towards the new picture
    int last = 0;
    bool moved = false;
    int silent = 0;
    uint32_t lastAt = millis();
#ifdef GM_WIDE_TOUCH_LOG
    const uint32_t start = lastAt;
    uint32_t frames = 0;
#endif
    while (silent < RELEASED_READS) { // the chip misses a read now and then
        int16_t x;
        int16_t y;
        const uint32_t now = millis();
        if (readTouch(&x, &y)) {
            silent = 0;
            const int position = vertical ? y : x;
            if (moved && now > lastAt)
                speed = 0.6f * speed + 0.4f * direction * (position - last) / static_cast<float>(now - lastAt);
            last = position;
            lastAt = now;
            moved = true;
            wanted = std::min(std::max(direction * (position - (vertical ? touchStartY : touchStartX)) / size, 0.0f), 1.0f);
        } else {
            silent++;
        }
        shown += (wanted - shown) * 0.5f; // closes the gap to the finger over a few frames, without a jump at the start
        if (moved) {
            pushMixed(next, shown);
#ifdef GM_WIDE_TOUCH_LOG
            frames++;
#endif
        } else {
            delay(5);
        }
    }
    const bool settle = !moved || speed > FLICK_PX_PER_MS || (shown > SETTLES_FROM && speed > -FLICK_PX_PER_MS);
    drag = settle ? DragResult::Settled : DragResult::Back;
#ifdef GM_WIDE_TOUCH_LOG
    ESP_LOGI(TAG, "drag: %u frames in %u ms, let go at %d%%, %d px/s", (unsigned)frames, (unsigned)(millis() - start),
             (int)(shown * 100), (int)(speed * 1000));
#endif
    return shown;
}

void WideDriver::pushMixed(const uint16_t *next, float progress) {
    static uint16_t rows[536 * ROWS_AT_ONCE]; // in internal RAM, which is faster than the frames' PSRAM
    const int w = width();
    const int h = height();
    const int shift = static_cast<int>(progress * (change == FrameChange::SlideUp ? h : w));
    const auto step = static_cast<uint32_t>(progress * 32);

    panel->startWrite();
    panel->writeAddrWindow(0, 0, w, h);
    for (int y = 0; y < h; y += ROWS_AT_ONCE) {
        for (int r = 0; r < ROWS_AT_ONCE; r++) {
            uint16_t *out = rows + r * w;
            const uint16_t *from = previousFrame + (y + r) * w;
            const uint16_t *to = next + (y + r) * w;
            switch (change) {
            case FrameChange::SlideLeft:
                memcpy(out, from + shift, (w - shift) * sizeof(uint16_t));
                memcpy(out + w - shift, to, shift * sizeof(uint16_t));
                break;
            case FrameChange::SlideRight:
                memcpy(out, to + w - shift, shift * sizeof(uint16_t));
                memcpy(out + shift, from, (w - shift) * sizeof(uint16_t));
                break;
            case FrameChange::SlideUp:
                memcpy(out, y + r + shift < h ? from + shift * w : to - (h - shift) * w, w * sizeof(uint16_t));
                break;
            default:
                for (int x = 0; x < w; x++)
                    out[x] = from[x] == to[x] ? to[x] : blend(from[x], to[x], step);
            }
        }
        panel->writePixels(rows, w * ROWS_AT_ONCE);
    }
    panel->endWrite();
}

uint8_t WideDriver::getPoint(int16_t *x, int16_t *y, uint8_t) {
    const uint8_t touched = readTouch(x, y);
    if (touched && !touching) {
        touchStartX = *x;
        touchStartY = *y;
    }
    touching = touched;
#ifdef GM_WIDE_TOUCH_LOG // bench: how well the chip follows a finger
    static int16_t x0, y0, x1, y1;
    static uint32_t since, reads;
    if (touched) {
        if (reads++ == 0) {
            x0 = *x;
            y0 = *y;
            since = millis();
        }
        x1 = *x;
        y1 = *y;
    } else if (reads > 0) {
        ESP_LOGI(TAG, "touch (%d,%d) to (%d,%d), %u reads in %u ms", x0, y0, x1, y1, (unsigned)reads,
                 (unsigned)(millis() - since));
        reads = 0;
    }
#endif
    return touched;
}

// The chip sleeps until a finger wakes it and does not answer until then, so silence means no touch.
uint8_t WideDriver::readTouch(int16_t *x, int16_t *y) {
    Wire.beginTransmission(TOUCH_ADDRESS);
    Wire.write(TOUCH_REG_FINGERS);
    if (Wire.endTransmission() != 0) {
        touchAwake = false;
        return 0;
    }
    if (!touchAwake) {
        Wire.beginTransmission(TOUCH_ADDRESS);
        Wire.write(TOUCH_REG_AUTO_SLEEP_OFF);
        Wire.write(0x01);
        touchAwake = Wire.endTransmission() == 0;
        return 0;
    }
    uint8_t d[5];
    if (Wire.requestFrom(TOUCH_ADDRESS, static_cast<uint8_t>(sizeof(d))) != sizeof(d))
        return 0;
    Wire.readBytes(d, sizeof(d));
    if (d[0] != 1) // it reports one finger; 0xFF is a glitch of a chip kept awake
        return 0;
    const int px = ((d[1] & 0x0F) << 8) | d[2];
    const int py = ((d[3] & 0x0F) << 8) | d[4];
    if (px >= width() || py >= height()) // the touch button beside the panel reports (120, 600)
        return 0;
    *x = px;
    *y = py;
    return 1;
}
