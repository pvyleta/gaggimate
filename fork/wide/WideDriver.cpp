#include "WideDriver.h"

#include <Arduino_GFX_Library.h>
#include <Wire.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <display/drivers/common/LV_Helper.h>
#include <esp_heap_caps.h>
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

// J1. GPIO43 and 44, where upstream's boards have the link, also carry the ESP32's boot messages.
constexpr uint8_t PIN_UART_TX = 16;
constexpr uint8_t PIN_UART_RX = 15;

constexpr uint8_t TOUCH_ADDRESS = 0x15;
constexpr uint8_t TOUCH_REG_FINGERS = 0x02;
constexpr uint8_t TOUCH_REG_AUTO_SLEEP_OFF = 0xFE;
constexpr uint8_t RTC_ADDRESS = 0x51; // only the Plus has a clock chip

constexpr uint32_t SLIDE_MS = 240;
constexpr uint32_t FADE_MS = 180;
constexpr uint32_t MEMORY_LOG_MS = 60000;
constexpr int DRAG_STARTS_PX = 15; // LVGL waits for 50, which feels late when the screen follows the finger
constexpr uint32_t TOUCH_READ_MS = 10;
constexpr BaseType_t TOUCH_CORE = 1; // the UI task's
constexpr uint32_t LANDED_MS = 150;
constexpr float FLICK_PX_PER_MS = 0.3f; // let go at this speed, a drag goes on where it was heading
constexpr float QUICK_PX_PER_MS = 0.5f; // a finger already gone when the drag began: a swipe above this, else a slipped tap
constexpr int MEANT_PX = 20;            // or having gone this far
constexpr float SETTLES_FROM = 0.4f;    // let go slower, it settles from this far in
constexpr float SHEET_SETTLES_FROM = 0.5f;
constexpr float THROW_MS = 150; // a row let go moves on as far as its speed would take it in this time
// Swipes that follow on each other keep the UI task waiting. The last one caught still has 2 s before FollowLimit ends it.
constexpr uint32_t CATCH_UNTIL_MS = FollowLimit::LONGEST_MS - 2000;
constexpr uint32_t REST_MS = 60;   // a touch beside a settling row, or on a settling sheet, hurries it to its place
constexpr uint32_t CATCH_MS = 100; // a settled row waits this long for the next swipe: LVGL then draws, blind to the touch
constexpr int PAST_END = 3;        // past its end, a row moves this many times less than the finger
constexpr int GAP_PX = 48;         // between the old and the new picture when they slide sideways

// BENCH: what the touch and the sheet do, printed only once no finger has come for 3 s, because printing keeps the next one
// waiting. T/t: the chip reports a finger / none, at x, y. GAP: ms without a read. PULL, FRAME, LIFT, SETTLED: pullSheet().
struct TraceEvent {
    uint32_t at;
    const char *what;
    int a, b;
};
TraceEvent trace[400];
size_t traced = 0;
uint32_t readAt = 0;
uint32_t fingerAt = 0;
bool fingerSeen = false;

void note(const char *what, int a = 0, int b = 0) {
    if (traced < sizeof(trace) / sizeof(trace[0]))
        trace[traced++] = {millis(), what, a, b};
}

void noteRead(bool touched, int x, int y) {
    const uint32_t now = millis();
    if (readAt != 0 && now - readAt > 40)
        note("GAP", static_cast<int>(now - readAt));
    readAt = now;
    if (touched)
        fingerAt = now;
    if (touched != fingerSeen)
        note(touched ? "T" : "t", touched ? x : 0, touched ? y : 0);
    fingerSeen = touched;
}

void printTrace() {
    if (traced == 0 || fingerSeen || millis() - fingerAt < 3000)
        return;
    for (size_t i = 0; i < traced; i++)
        ESP_LOGI(TAG, "swipe %u %s %d %d", (unsigned)trace[i].at, trace[i].what, trace[i].a, trace[i].b);
    traced = 0;
    readAt = 0; // the printing is no gap
}

// a to b in 32 steps, all three colours of an RGB565 pixel at once
inline uint16_t blend(uint32_t a, uint32_t b, uint32_t step) {
    constexpr uint32_t MASK = 0x07E0F81F;
    a = (a | a << 16) & MASK;
    b = (b | b << 16) & MASK;
    const uint32_t mixed = ((a * (32 - step) + b * step) >> 5) & MASK;
    return static_cast<uint16_t>(mixed | mixed >> 16);
}

// Where a movement is after this share of its time: quick at first, slow at the end.
float eased(float from, float to, float share) {
    const float left = 1.0f - share;
    return to + (from - to) * left * left * left;
}

bool answers(uint8_t address) {
    Wire.beginTransmission(address);
    return Wire.endTransmission() == 0;
}

struct I2cStart {
    TaskHandle_t caller;
    bool plus;
    bool touch;
};

void startI2c(I2cStart &start) {
    Wire.begin(PIN_SDA, PIN_SCL);
    start.plus = answers(RTC_ADDRESS);
    start.touch = answers(TOUCH_ADDRESS);
}

// The I2C interrupt runs on the core that starts Wire, and setup() runs on the other one. ESP-IDF 4.4's interrupt still
// writes its state after it has reported a transfer as done. A task on another core can have started the next transfer by
// then, its state is lost, and the interrupt fires without end until the watchdog restarts the display. On the core of the
// tasks that read the touch, the interrupt always finishes first (#535).
void startI2cOnTouchCore(I2cStart &start) {
    start.caller = xTaskGetCurrentTaskHandle();
    const auto task = [](void *arg) {
        auto *s = static_cast<I2cStart *>(arg);
        startI2c(*s);
        xTaskNotifyGive(s->caller);
        vTaskDelete(nullptr);
    };
    if (xTaskCreatePinnedToCore(task, "i2c", 4096, &start, 2, nullptr, TOUCH_CORE) == pdPASS) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    } else {
        ESP_LOGW(TAG, "no memory for the I2C start task: touch reads can restart the display");
        startI2c(start);
    }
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
    // The controller's receiver sees an idle line until the UART takes the pin over.
    pinMode(PIN_UART_TX, OUTPUT);
    digitalWrite(PIN_UART_TX, HIGH);

    pinMode(PIN_POWER, OUTPUT);
    digitalWrite(PIN_POWER, HIGH);
    delay(50);

    I2cStart i2c = {};
    startI2cOnTouchCore(i2c);
    const bool plus = i2c.plus;
    ESP_LOGI(TAG, "1.91\" %s, touch %s", plus ? "Plus (SPI)" : "(QSPI)", i2c.touch ? "found" : "silent or asleep");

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

UartConf WideDriver::getUARTConf() { return {PIN_UART_TX, PIN_UART_RX}; }

void WideDriver::setBrightness(int brightness) {
    bus->beginWrite();
    bus->writeC8D8(RM67162_BRIGHTNESS, std::min(std::max(brightness, 0) * 16, 255));
    bus->endWrite();
}

void WideDriver::pushColors(uint16_t x, uint16_t y, uint16_t width, uint16_t height, uint16_t *data) {
    // In direct mode LVGL calls this for every redrawn part, each time with the whole frame: the last call has them all.
    if (!lv_disp_flush_is_last(lv_disp_get_default()->driver))
        return;
    if (changePending) {
        changePending = false;
        playChange(data);
        panel->draw16bitRGBBitmap(x, y, data, width, height);
        return;
    }
    // A whole frame takes 16 ms, so only the parts that LVGL has redrawn go out.
    const lv_disp_t *disp = lv_disp_get_default();
    for (uint32_t i = 0; i < disp->inv_p; i++)
        if (!disp->inv_area_joined[i])
            pushPart(data, disp->inv_areas[i]);
}

void WideDriver::pushPixels(const FrameArea &area, const uint16_t *pixels, int16_t stride) {
    // LVGL's frame gets them too: slides start from it, and LVGL sends parts of it again.
    auto *frame = static_cast<uint16_t *>(lv_disp_get_default()->driver->draw_buf->buf1);
    const int w = area.w;
    panel->startWrite();
    panel->writeAddrWindow(area.x, area.y, w, area.h);
    for (int y = 0; y < area.h; y += ROWS_AT_ONCE) {
        const int count = std::min(ROWS_AT_ONCE, area.h - y);
        for (int r = 0; r < count; r++) {
            uint16_t *row = rows + r * w;
            memcpy(row, pixels + (y + r) * stride, w * sizeof(uint16_t));
            memcpy(frame + (area.y + y + r) * WIDTH + area.x, row, w * sizeof(uint16_t));
        }
        panel->writePixels(rows, w * count);
    }
    panel->endWrite();
}

void WideDriver::pushPart(const uint16_t *frame, const lv_area_t &part) {
    // The panel takes only even positions and sizes.
    const int x = part.x1 & ~1;
    const int y = part.y1 & ~1;
    const int w = std::min((part.x2 | 1) + 1, WIDTH) - x;
    const int h = std::min((part.y2 | 1) + 1, HEIGHT) - y;
    panel->startWrite();
    panel->writeAddrWindow(x, y, w, h);
    for (int row = 0; row < h; row += ROWS_AT_ONCE) {
        const int count = std::min(ROWS_AT_ONCE, h - row);
        for (int r = 0; r < count; r++)
            memcpy(rows + r * w, frame + (y + row + r) * WIDTH + x, w * sizeof(uint16_t));
        panel->writePixels(rows, w * count);
    }
    panel->endWrite();
}

void WideDriver::animateNextFrame(const FrameAnimation &next) {
    stopWatching();
    drag = DragResult::Settled;
    const size_t bytes = sizeof(uint16_t) * width() * height();
    if (previousFrame == nullptr)
        previousFrame = static_cast<uint16_t *>(ps_malloc(bytes));
    if (previousFrame == nullptr)
        return;
    animation = next;
    // In direct mode LVGL's one buffer holds the whole picture.
    const auto *shown = static_cast<const uint16_t *>(lv_disp_get_default()->driver->draw_buf->buf1);
    if (animation.followFinger) { // drawing the new picture takes about 40 ms, so the old one starts to move without it
        drag = DragResult::Pending;
        beginDrag();
        readDrag();
        pushMixed(shown, nullptr, dragged());
        startWatching();
    }
    memcpy(previousFrame, shown, bytes);
    changePending = true;
    // So that a flush comes even if the new picture is the same as the old one.
    const FrameArea whole = {0, 0, static_cast<int16_t>(width()), static_cast<int16_t>(height())};
    const FrameArea &area = animation.areaCount > 0 ? animation.areas[0] : whole;
    const lv_area_t redraw = {area.x, area.y, static_cast<lv_coord_t>(area.x + area.w - 1),
                              static_cast<lv_coord_t>(area.y + area.h - 1)};
    lv_obj_invalidate_area(lv_scr_act(), &redraw);
}

// Fast at first, then easing out.
template <typename Show> void WideDriver::ease(float from, float to, uint32_t duration, Show show) {
    const uint32_t start = millis();
    for (uint32_t t = 0; t < duration; t = millis() - start) {
        show(eased(from, to, static_cast<float>(t) / duration));
    }
}

// Blocks the UI task until the change is done, so LVGL sees no touches in between.
void WideDriver::playChange(uint16_t *next) {
    const float from = animation.followFinger ? followFinger(next) : 0.0f; // sets drag
    const bool back = animation.followFinger && drag == DragResult::Back;
    const float to = back ? 0.0f : 1.0f;
    const auto duration =
        static_cast<uint32_t>((animation.change == FrameChange::Fade ? FADE_MS : SLIDE_MS) * std::max(fabsf(to - from), 0.3f));
    ease(from, to, duration, [&](float at) { pushMixed(previousFrame, next, at); });
    if (back) // LVGL goes on from the old picture
        memcpy(next, previousFrame, sizeof(uint16_t) * width() * height());
#ifdef GM_WIDE_TOUCH_LOG
    ESP_LOGI(TAG, "%s%s", animation.change == FrameChange::Fade ? "fade" : "slide", back ? " back" : "");
#endif
}

void WideDriver::trackTouch(int16_t x, int16_t y) {
    touchX = x;
    touchY = y;
    touchedAt = millis();
}

bool WideDriver::fingerJustLanded() const { return touching && millis() - touchStartAt < LANDED_MS; }

// How far the finger has gone since it touched, in the direction of the change, in pixels.
int WideDriver::fingerTravel() const {
    switch (animation.change) {
    case FrameChange::SlideUp:
        return touchStartY - touchY;
    case FrameChange::SlideDown:
        return touchY - touchStartY;
    case FrameChange::SlideLeft:
        return touchStartX - touchX;
    default:
        return touchX - touchStartX;
    }
}

bool WideDriver::slidesVertically() const {
    return animation.change == FrameChange::SlideUp || animation.change == FrameChange::SlideDown;
}

// The same as a share of what moves, 0 to 1.
float WideDriver::dragged() const {
    const bool vertical = slidesVertically();
    int size = vertical ? HEIGHT : WIDTH;
    if (animation.areaCount > 0)
        size = vertical ? animation.areas[0].h : animation.areas[0].w;
    if (!vertical)
        size += GAP_PX;
    return std::min(std::max(static_cast<float>(fingerTravel()) / size, 0.0f), 1.0f);
}

void WideDriver::beginDrag() {
    dragSpeed = fingerTravel() / static_cast<float>(std::max<uint32_t>(touchedAt - touchStartAt, 1)); // on average so far
    dragRead = false;
    abandoned = false;
    release.seen();
}

// Reads the finger once. False without one.
bool WideDriver::readDrag() {
    int16_t x;
    int16_t y;
    if (!readTouch(&x, &y)) {
        release.missed(millis());
        return false;
    }
    release.seen();
    const int before = fingerTravel();
    const uint32_t beforeAt = touchedAt;
    trackTouch(x, y);
    if (touchedAt > beforeAt)
        dragSpeed = 0.6f * dragSpeed + 0.4f * (fingerTravel() - before) / static_cast<float>(touchedAt - beforeAt);
    dragRead = true;
    return true;
}

bool WideDriver::lifted() const { return release.lifted(millis()); }

// Calls show() after every read of the finger until it lifts, or has been there too long to be a finger, counted from since.
template <typename Show> void WideDriver::followUntilLifted(Show show, uint32_t since) {
#ifdef GM_WIDE_TOUCH_LOG
    const uint32_t start = millis();
    uint32_t frames = 0;
#endif
    FollowLimit limit(touchX, touchY, millis(), since);
    while (!lifted()) {
        if (limit.over(touchX, touchY, millis())) {
            abandoned = true;
            dragSpeed = 0;
            guard.ignoreUntilLifted(touchX, touchY, millis());
            ESP_LOGW(TAG, "a touch at (%d,%d) never ended: ignored until it lifts", touchX, touchY);
            break;
        }
        if (!readDrag()) {
            delay(3);
            continue;
        }
        show();
#ifdef GM_WIDE_TOUCH_LOG
        frames++;
#endif
    }
    touching = false; // the next touch is a new one, even if it lands before LVGL reads again
    owesRelease = true;
#ifdef GM_WIDE_TOUCH_LOG
    ESP_LOGI(TAG, "drag: %u frames in %u ms, let go after %d px, %d px/s", (unsigned)frames, (unsigned)(millis() - start),
             fingerTravel(), (int)(dragSpeed * 1000));
#endif
}

// LVGL can take longer to draw the new picture than a quick swipe lasts, so a task of its own follows the finger meanwhile.
void WideDriver::startWatching() {
    if (watcher == nullptr) {
        watcherDone = xSemaphoreCreateBinary();
        if (watcherDone == nullptr ||
            xTaskCreatePinnedToCore(watchTask, "touch", 4096, this, 2, &watcher, TOUCH_CORE) != pdPASS) {
            watcher = nullptr;
            return;
        }
    }
    watch = true;
    watching = true;
    xTaskNotifyGive(watcher);
}

void WideDriver::stopWatching() {
    if (!watching)
        return;
    watch = false;
    xSemaphoreTake(watcherDone, portMAX_DELAY);
    watching = false;
}

void WideDriver::watchTask(void *arg) {
    auto *self = static_cast<WideDriver *>(arg);
    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        while (self->watch && !self->lifted()) {
            self->readDrag();
            vTaskDelay(pdMS_TO_TICKS(5));
        }
        xSemaphoreGive(self->watcherDone);
    }
}

// Whether a drag let go goes on to its end, having come this share of the way.
bool WideDriver::settles(float share, float from) const {
    if (abandoned)
        return false;
    if (!dragRead)
        return dragSpeed > QUICK_PX_PER_MS || fingerTravel() > MEANT_PX;
    return dragSpeed > FLICK_PX_PER_MS || (share > from && dragSpeed > -FLICK_PX_PER_MS);
}

// Moves the new picture with the finger until it lifts. Returns how far in it is then, 0 to 1, and sets drag.
float WideDriver::followFinger(const uint16_t *next) {
    stopWatching();
    followUntilLifted([&] { pushMixed(previousFrame, next, dragged()); }, millis());
    const float shown = dragged();
    const bool settle = settles(shown, SETTLES_FROM);
    drag = settle ? DragResult::Settled : DragResult::Back;
    return shown;
}

// Whether a new finger has landed while the driver moves a row by itself. Then the next drag starts at it.
bool WideDriver::fingerLands() {
    int16_t x;
    int16_t y;
    const bool touched = readTouch(&x, &y);
    if (!guard.passes(touched, x, y, touchX, touchY, millis()))
        return false;
    touchStartX = x;
    touchStartY = y;
    touchStartAt = millis();
    trackTouch(x, y);
    release.seen();
    touching = true;
    return true;
}

int16_t WideDriver::slideStrip(const StripSlide &slide) {
    const FrameAnimation pending = animation;
    animation = FrameAnimation{};
    animation.change = FrameChange::SlideLeft;
    const uint32_t startedAt = millis();
    const float column = std::max<int16_t>(slide.column, 1);
    float start = slide.start;
    float at = start;
    float target = start;
    const auto follow = [&] {
        at = start + fingerTravel();
        if (at < 0)
            at /= PAST_END;
        else if (at > slide.last)
            at = slide.last + (at - slide.last) / PAST_END;
        pushStrip(slide, static_cast<int>(at));
    };
    bool caught = false; // by a new finger, while it settled
    do {
        beginDrag();
        follow();
        followUntilLifted(follow, startedAt);
        // A finger that only stopped the row does not choose another place for it.
        if (!caught || std::abs(fingerTravel()) >= DRAG_STARTS_PX) {
            target = roundf((at + dragSpeed * THROW_MS) / column) * column;
            if (dragSpeed > FLICK_PX_PER_MS)
                target = std::max(target, ceilf(at / column) * column);
            else if (dragSpeed < -FLICK_PX_PER_MS)
                target = std::min(target, floorf(at / column) * column);
            target = std::min(std::max(target, 0.0f), static_cast<float>(slide.last));
        }

        const auto duration = static_cast<uint32_t>(SLIDE_MS * std::min(std::max(fabsf(target - at) / column, 0.3f), 1.0f));
        const bool mayCatch = millis() - startedAt < CATCH_UNTIL_MS;
        caught = false;
        const float from = at;
        const uint32_t settlesAt = millis();
        for (uint32_t t = 0; t < duration + (mayCatch ? CATCH_MS : 0) && !caught; t = millis() - settlesAt) {
            if (at != target || t < duration) {
                at = t < duration ? eased(from, target, static_cast<float>(t) / duration) : target;
                pushStrip(slide, static_cast<int>(at));
            } else {
                delay(3);
            }
            if (!mayCatch || !fingerLands())
                continue;
            const FrameArea &row = slide.area;
            caught = touchX >= row.x && touchX < row.x + row.w && touchY >= row.y && touchY < row.y + row.h;
            if (!caught) { // it is for another control: LVGL gets it next, as a touch that has passed the guard
                ease(at, target, REST_MS, [&](float x) { pushStrip(slide, static_cast<int>(x)); });
                break;
            }
        }
        start = at; // where the finger would be: past an end, the row moves less than it
        if (at < 0)
            start = at * PAST_END;
        else if (at > slide.last)
            start = slide.last + (at - slide.last) * PAST_END;
    } while (caught);
    animation = pending;
    pushStrip(slide, static_cast<int>(target));
    return static_cast<int16_t>(target);
}

// Shows the picture from its column x on, black where it has ended.
void WideDriver::pushStrip(const StripSlide &slide, int x) {
    const int w = slide.area.w;
    const int from = std::max(x, 0);
    const int count = std::min(x + w, static_cast<int>(slide.width)) - from;
    panel->startWrite();
    panel->writeAddrWindow(slide.area.x, slide.area.y, w, slide.area.h);
    for (int y = 0; y < slide.area.h; y += ROWS_AT_ONCE) {
        const int lines = std::min(ROWS_AT_ONCE, slide.area.h - y);
        if (count < w)
            std::fill_n(rows, w * lines, BLACK);
        for (int r = 0; r < lines && count > 0; r++)
            memcpy(rows + r * w + from - x, slide.pixels + (y + r) * slide.stride + from, count * sizeof(uint16_t));
        panel->writePixels(rows, w * lines);
    }
    panel->endWrite();
}

// Where the area starts in LVGL's frame: in direct mode its one buffer holds the whole picture.
uint16_t *WideDriver::frameAt(const FrameArea &area) {
    return static_cast<uint16_t *>(lv_disp_get_default()->driver->draw_buf->buf1) + area.y * WIDTH + area.x;
}

bool WideDriver::pullSheet(const SheetPull &asked) {
    note("PULL", asked.opening, asked.sheet == nullptr);
    SheetPull pull = asked;
    if (pull.sheet == nullptr)
        pull.sheet = frameAt(pull.area); // LVGL draws nothing while this runs
    const FrameAnimation pending = animation;
    animation = FrameAnimation{};
    animation.change = pull.opening ? FrameChange::SlideDown : FrameChange::SlideUp;
    const float h = pull.area.h;
    float open = 0;
    const auto show = [&] {
        const float travel = std::min(std::max(static_cast<float>(fingerTravel()), 0.0f), h);
        open = pull.opening ? travel : h - travel;
        pushSheet(pull, static_cast<int>(open));
    };
    beginDrag();
    show();
    note("FRAME", fingerTravel());
    followUntilLifted(show, millis());
    note("LIFT", fingerTravel(), static_cast<int>(dragSpeed * 1000));
    const bool settle = settles((pull.opening ? open : h - open) / h, SHEET_SETTLES_FROM);
    animation = pending;

    const bool ends = settle == pull.opening;
    const float target = ends ? h : 0.0f;
    const auto duration = static_cast<uint32_t>(SLIDE_MS * std::max(fabsf(target - open) / h, 0.3f));
    settleSheet(pull, open, target, duration);
    return ends;
}

// Moves the sheet on by itself to one of its ends, sooner when a finger lands, and leaves the picture in LVGL's frame.
void WideDriver::settleSheet(const SheetPull &pull, float from, float to, uint32_t duration) {
    const auto show = [&](float at) { pushSheet(pull, static_cast<int>(at)); };
    const uint32_t settlesAt = millis();
    for (uint32_t t = 0; t < duration; t = millis() - settlesAt) {
        const float at = eased(from, to, static_cast<float>(t) / duration);
        show(at);
        if (fingerLands()) { // LVGL gets it next, as a touch that has passed the guard
            ease(at, to, std::min(REST_MS, duration - t), show);
            break;
        }
    }
    show(to);
    uint16_t *frame = frameAt(pull.area);
    const uint16_t *shown = to > 0 ? pull.sheet : pull.under;
    for (int y = 0; shown != frame && y < pull.area.h; y++)
        memcpy(frame + y * WIDTH, shown + y * pull.stride, pull.area.w * sizeof(uint16_t));
    note("SETTLED", to > 0);
}

void WideDriver::slideSheet(const SheetPull &pull) {
    const float h = pull.area.h;
    const float target = pull.opening ? h : 0.0f;
    note("SLIDE");
    settleSheet(pull, h - target, target, SLIDE_MS);
}

// Shows the sheet's last rows above, as many as are open, and what it covers below them.
void WideDriver::pushSheet(const SheetPull &pull, int open) {
    const int w = pull.area.w;
    const int h = pull.area.h;
    panel->startWrite();
    panel->writeAddrWindow(pull.area.x, pull.area.y, w, h);
    for (int y = 0; y < h; y += ROWS_AT_ONCE) {
        const int lines = std::min(ROWS_AT_ONCE, h - y);
        for (int r = 0; r < lines; r++) {
            const int row = y + r;
            const uint16_t *from = row < open ? pull.sheet + (h - open + row) * pull.stride : pull.under + row * pull.stride;
            memcpy(rows + r * w, from, w * sizeof(uint16_t));
        }
        panel->writePixels(rows, w * lines);
    }
    panel->endWrite();
}

// Without a next picture, what it would fill stays in the old one's background colour.
void WideDriver::pushMixed(const uint16_t *old, const uint16_t *next, float progress) {
    if (animation.areaCount == 0)
        pushArea(old, next, {0, 0, static_cast<int16_t>(width()), static_cast<int16_t>(height())}, progress);
    for (size_t i = 0; i < animation.areaCount; i++)
        pushArea(old, next, animation.areas[i], progress);
}

void WideDriver::pushArea(const uint16_t *old, const uint16_t *next, const FrameArea &area, float progress) {
    const int stride = width();
    const int w = area.w;
    const int h = area.h;
    const int shift = static_cast<int>(progress * (slidesVertically() ? h : w + GAP_PX));
    const auto step = static_cast<uint32_t>(progress * 32);
    const int corner = area.y * stride + area.x;
    const uint16_t background = old[0];

    panel->startWrite();
    panel->writeAddrWindow(area.x, area.y, w, h);
    for (int y = 0; y < h; y += ROWS_AT_ONCE) {
        const int count = std::min(ROWS_AT_ONCE, h - y);
        for (int r = 0; r < count; r++) {
            uint16_t *out = rows + r * w;
            const uint16_t *from = old + corner + (y + r) * stride;
            const uint16_t *to = next == nullptr ? nullptr : next + corner + (y + r) * stride;
            switch (animation.change) {
            case FrameChange::SlideLeft:
            case FrameChange::SlideRight: {
                const bool left = animation.change == FrameChange::SlideLeft;
                const int oldLeft = std::max(w - shift, 0);
                const int newIn = std::max(shift - GAP_PX, 0);
                std::fill_n(out, w, background);
                memcpy(left ? out : out + w - oldLeft, left ? from + w - oldLeft : from, oldLeft * sizeof(uint16_t));
                if (to != nullptr)
                    memcpy(left ? out + w - newIn : out, left ? to : to + w - newIn, newIn * sizeof(uint16_t));
                break;
            }
            case FrameChange::SlideUp:
                if (y + r + shift < h)
                    memcpy(out, from + shift * stride, w * sizeof(uint16_t));
                else if (to == nullptr)
                    std::fill_n(out, w, background);
                else
                    memcpy(out, to - (h - shift) * stride, w * sizeof(uint16_t));
                break;
            case FrameChange::SlideDown:
                if (y + r >= shift)
                    memcpy(out, from - shift * stride, w * sizeof(uint16_t));
                else if (to == nullptr)
                    std::fill_n(out, w, background);
                else
                    memcpy(out, to + (h - shift) * stride, w * sizeof(uint16_t));
                break;
            default:
                for (int x = 0; x < w; x++)
                    out[x] = from[x] == to[x] ? to[x] : blend(from[x], to[x], step);
            }
        }
        panel->writePixels(rows, w * count);
    }
    panel->endWrite();
}

// Once a minute: what the screens leave of the internal RAM, the PSRAM and the UI task's stack. LVGL reads the touch in that
// task, so the stack is its own.
void WideDriver::logMemory() {
    const uint32_t now = millis();
    if (memoryLoggedAt != 0 && now - memoryLoggedAt < MEMORY_LOG_MS)
        return;
    memoryLoggedAt = now;
    ESP_LOGI(TAG, "memory: internal %u free, %u at least, %u in one piece; PSRAM %u free; UI stack %u never used",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)uxTaskGetStackHighWaterMark(nullptr));
}

uint8_t WideDriver::getPoint(int16_t *x, int16_t *y, uint8_t) {
    logMemory();
    printTrace();
    if (watching) { // the chip is the watcher's
        *x = touchX;
        *y = touchY;
        return !lifted();
    }
    // After a drag LVGL ignores the touch until it has read a release. The next finger can land while the row still settles,
    // and LVGL would take it for the old one and ignore the whole swipe.
    if (owesRelease) {
        owesRelease = false;
        return 0;
    }
    uint8_t touched = readTouch(x, y);
    if (touched) {
        release.seen();
    } else if (touching) {
        release.missed(millis());
        if (!lifted()) { // a missed read must not end a drag or double a tap
            *x = touchX;
            *y = touchY;
            return 1;
        }
    }
#ifdef GM_WIDE_TOUCH_LOG
    const int16_t firstX = touched ? *x : 0;
    const int16_t firstY = touched ? *y : 0;
    const uint32_t firstAt = millis();
#endif
    // The reads that make it a touch follow at once: LVGL's next one can be 90 ms away while it draws, and a tap over by then.
    while (!touching && !guard.passes(touched, *x, *y, touchX, touchY, millis())) {
        if (!guard.holding()) {
            touched = 0;
            break;
        }
        delay(TOUCH_READ_MS);
        touched = readTouch(x, y);
    }
#ifdef GM_WIDE_TOUCH_LOG
    if (!touching && millis() - firstAt >= TOUCH_READ_MS)
        ESP_LOGI(TAG, "touch held %u ms at (%d,%d), then %s (%d,%d)", (unsigned)(millis() - firstAt), firstX, firstY,
                 touched ? "at" : "gone", touched ? *x : 0, touched ? *y : 0);
#endif
    if (touched && !touching) {
        touchStartX = *x;
        touchStartY = *y;
        touchStartAt = millis();
    }
    if (touched)
        trackTouch(*x, *y);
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
    const uint8_t touched = readChip(x, y);
    noteRead(touched, *x, *y);
    return touched;
}

uint8_t WideDriver::readChip(int16_t *x, int16_t *y) {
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
