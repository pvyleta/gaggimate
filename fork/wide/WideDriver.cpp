#include "WideDriver.h"

#include <Arduino_GFX_Library.h>
#include <Wire.h>
#include <algorithm>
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
}

void WideDriver::setBrightness(int brightness) {
    bus->beginWrite();
    bus->writeC8D8(RM67162_BRIGHTNESS, std::min(std::max(brightness, 0) * 16, 255));
    bus->endWrite();
}

void WideDriver::pushColors(uint16_t x, uint16_t y, uint16_t width, uint16_t height, uint16_t *data) {
    panel->draw16bitRGBBitmap(x, y, data, width, height);
}

uint8_t WideDriver::getPoint(int16_t *x, int16_t *y, uint8_t) {
    const uint8_t touched = readTouch(x, y);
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
