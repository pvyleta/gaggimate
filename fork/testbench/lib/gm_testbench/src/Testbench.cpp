// The simulated machine under GaggiMate's controller firmware. The linker sends the controller's pin, I2C and analogue
// calls here (--wrap, fork/testbench/platformio.ini), so that upstream's sources, its sensor drivers included, stay as they
// are. Outputs still reach the real pins; inputs never do, apart from the zero-cross signal, which the chip makes itself
// and takes back in on the same pin. README.md lists the commands on the USB port.
#include "Plant.h"
#include <Arduino.h>
#include <ControllerConfig.h>
#include <atomic>
#include <esp_timer.h>
#include <soc/io_mux_reg.h>

namespace {

const ControllerConfig &BOARD = GM_PRO_REV_11;
constexpr float SENSOR_FULL_SCALE_V = 6.144f; // the ADS1115's range with the gain the controller sets
constexpr uint8_t ADC_ADDRESS = 0x48;
constexpr uint8_t ADC_BUS = 1;
constexpr int64_t CONVERSION_US = 1163; // 860 samples a second
constexpr int STEP_MS = 10;
constexpr uint8_t ZERO_CROSS_LEDC = 7;
constexpr uint8_t ZERO_CROSS_BITS = 12;
constexpr uint32_t PAIR_ON_BOOT = 0x50414952;

RTC_NOINIT_ATTR uint32_t pairOnBoot;

enum class Thermocouple { Ok, Open, Silent };

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

// How long an output was on, and when it was last on. Written from the zero-cross interrupt too.
struct Output {
    bool on = false;
    int64_t since = 0;
    int64_t onUs = 0;
    int64_t lastOn = 0;

    void account(int64_t now) {
        if (on) {
            onUs += now - since;
            lastOn = now;
        }
        since = now;
    }
};
enum { HEATER, PUMP, VALVE, ALT, OUTPUTS };
Output outputs[OUTPUTS];
uint8_t outputPins[OUTPUTS];

// What the pin and bus calls read: the plant task writes them, the controller's tasks read them.
std::atomic<float> probeC{25};
std::atomic<float> pressureBar{0};
std::atomic<float> sensorRangeBar{16};
std::atomic<Thermocouple> thermocouple{Thermocouple::Ok};
std::atomic<bool> adcAnswers{true};
std::atomic<bool> brewSwitch{false}, steamSwitch{false};

// --- MAX31855, bit by bit: the driver clocks 32 bits out of it with digitalWrite() and digitalRead().
uint32_t thermoFrame;
int thermoBit = -1;
bool thermoClock;

uint32_t thermocoupleFrame() {
    if (thermocouple == Thermocouple::Silent)
        return 0xFFFFFFFF;
    const auto quarters = static_cast<int32_t>(lroundf(probeC * 4));
    uint32_t frame = (static_cast<uint32_t>(quarters) & 0x3FFF) << 18 | static_cast<uint32_t>(35 * 16) << 4;
    if (thermocouple == Thermocouple::Open)
        frame |= 1u << 16 | 1u;
    return frame;
}

// --- ADS1115 on the pressure sensor's bus.
uint8_t adcPointer;
uint16_t adcConfig = 0x8583;
int16_t adcValue;
int64_t adcStarted;

void adcConvert() {
    const int channel = (adcConfig >> 12 & 7) - 4;
    // 0.5 V at 0 bar to 4.5 V at the sensor's range, with the ripple of a real reading.
    const float ripple = (static_cast<int>(esp_random() % 41) - 20) * 0.0005f;
    const float volts = channel == 0 ? 0.5f + 4 * pressureBar / sensorRangeBar + ripple : 0;
    adcValue = static_cast<int16_t>(std::min(volts, 5.0f) / SENSOR_FULL_SCALE_V * 32767);
    adcStarted = esp_timer_get_time();
}

bool isAdc(uint8_t bus, uint16_t address) { return bus == ADC_BUS && address == ADC_ADDRESS && adcAnswers; }

void busTime(size_t bytes) { delayMicroseconds((bytes + 1) * 9 * 10 / 4); } // 400 kHz

// --- The USB port: lines that start with "!" are for the bench, the rest goes on to the controller.
QueueHandle_t passedOn;

void say(const char *format, ...) __attribute__((format(printf, 1, 2)));
void say(const char *format, ...) {
    char line[420];
    va_list args;
    va_start(args, format);
    const int length = vsnprintf(line, sizeof(line) - 2, format, args);
    va_end(args);
    const size_t end = std::min<size_t>(length, sizeof(line) - 3);
    line[end] = '\n';
    // One write, started on a fresh line: the controller's log shares the port.
    Serial.write(reinterpret_cast<const uint8_t *>(line), end + 1);
}

} // namespace

extern "C" {
int __real_digitalRead(uint8_t pin);
void __real_digitalWrite(uint8_t pin, uint8_t value);
void __real_attachInterrupt(uint8_t pin, void (*handler)(), int mode);
void __real__Z5setupv();
int __real__ZN5HWCDC9availableEv(HWCDC *self);
int __real__ZN5HWCDC4readEv(HWCDC *self);

void ARDUINO_ISR_ATTR __wrap_digitalWrite(uint8_t pin, uint8_t value) {
    __real_digitalWrite(pin, value);
    for (int i = 0; i < OUTPUTS; i++) {
        if (outputPins[i] != pin)
            continue;
        portENTER_CRITICAL_SAFE(&lock);
        if (outputs[i].on != (value != 0)) {
            outputs[i].account(esp_timer_get_time());
            outputs[i].on = value != 0;
        }
        portEXIT_CRITICAL_SAFE(&lock);
        return;
    }
    if (pin == BOARD.maxCsPin) {
        if (value == LOW)
            thermoFrame = thermocoupleFrame();
        thermoBit = value == LOW ? 31 : -1;
    } else if (pin == BOARD.maxSckPin) {
        if (value != LOW && !thermoClock && thermoBit >= 0)
            thermoBit--;
        thermoClock = value != LOW;
    }
}

// Everything that is not modelled reads high: nothing fitted, nothing pressed.
int ARDUINO_ISR_ATTR __wrap_digitalRead(uint8_t pin) {
    if (pin == BOARD.maxMisoPin)
        return thermoBit < 0 ? HIGH : thermoFrame >> thermoBit & 1;
    if (pin == BOARD.brewButtonPin)
        return brewSwitch ? LOW : HIGH;
    if (pin == BOARD.steamButtonPin)
        return steamSwitch ? LOW : HIGH;
    return HIGH;
}

// The controller's own interrupt on the zero-cross pin, with the chip's PWM driving that pin: one low pulse of 1 ms per
// half wave of 50 Hz.
void __wrap_attachInterrupt(uint8_t pin, void (*handler)(), int mode) {
    __real_attachInterrupt(pin, handler, mode);
    if (pin != BOARD.pumpSensePin)
        return;
    ledcSetup(ZERO_CROSS_LEDC, 100, ZERO_CROSS_BITS);
    ledcAttachPin(pin, ZERO_CROSS_LEDC);
    ledcWrite(ZERO_CROSS_LEDC, (1 << ZERO_CROSS_BITS) * 9 / 10);
    PIN_INPUT_ENABLE(GPIO_PIN_MUX_REG[pin]); // the PWM set-up turned the input off
}

// The divider that names the board: the middle of the board's 100 mV step.
uint32_t __wrap_analogReadMilliVolts(uint8_t) { return BOARD.autodetectValue * 100 + 50; }

esp_err_t __wrap_i2cWrite(uint8_t bus, uint16_t address, const uint8_t *data, size_t size, uint32_t) {
    busTime(size);
    if (!isAdc(bus, address))
        return ESP_FAIL;
    if (size > 0)
        adcPointer = data[0];
    if (size == 3 && adcPointer == 1) {
        adcConfig = data[1] << 8 | data[2];
        if (adcConfig & 0x8000)
            adcConvert();
    }
    return ESP_OK;
}

esp_err_t __wrap_i2cRead(uint8_t bus, uint16_t address, uint8_t *data, size_t size, uint32_t, size_t *count) {
    busTime(size);
    *count = 0;
    if (!isAdc(bus, address))
        return ESP_FAIL;
    const bool ready = esp_timer_get_time() - adcStarted >= CONVERSION_US;
    const uint16_t value = adcPointer == 1 ? (adcConfig & 0x7FFF) | (ready ? 0x8000 : 0) : static_cast<uint16_t>(adcValue);
    for (size_t i = 0; i < size; i++)
        data[i] = i == 0 ? value >> 8 : value;
    *count = size;
    return ESP_OK;
}

int __wrap__ZN5HWCDC9availableEv(HWCDC *) { return passedOn ? uxQueueMessagesWaiting(passedOn) : 0; }

int __wrap__ZN5HWCDC4readEv(HWCDC *) {
    char c;
    return passedOn && xQueueReceive(passedOn, &c, 0) == pdTRUE ? c : -1;
}
}

namespace {

Plant plant;
uint32_t reportEveryMs = 0;

// Seconds since the output was last on, -1 if it never was.
float idleSeconds(int output, int64_t now) {
    const Output &o = outputs[output];
    return o.on ? 0 : o.lastOn == 0 ? -1 : (now - o.lastOn) / 1e6f;
}

void report(const float (&duty)[OUTPUTS]) {
    static const char *const BASKETS[] = {"none", "coffee", "blind"};
    const int64_t now = esp_timer_get_time();
    say("@bench {\"t\":%.2f,\"shown\":%.2f,\"probe\":%.2f,\"water\":%.2f,\"bar\":%.2f,\"pumped\":%.2f,\"cup\":%.1f,\"wand\":%.1f,"
        "\"heater\":%.0f,\"pump\":%.0f,\"valve\":%d,\"alt\":%d,\"heaterIdle\":%.2f,\"pumpIdle\":%.2f,\"valveIdle\":%.2f,"
        "\"knob\":%.2f,\"basket\":\"%s\",\"heap\":%u}",
        now / 1e6, plant.shown(), plant.probe(), plant.water(), plant.bar(), plant.pumpFlow(), plant.cup(), plant.wand(),
        duty[HEATER] * 100, duty[PUMP] * 100, outputs[VALVE].on, outputs[ALT].on, idleSeconds(HEATER, now),
        idleSeconds(PUMP, now), idleSeconds(VALVE, now), plant.knob, BASKETS[static_cast<int>(plant.basket())],
        heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

void setMains(bool on) {
    plant.mains = on;
    ledcWrite(ZERO_CROSS_LEDC, on ? (1 << ZERO_CROSS_BITS) * 9 / 10 : 1 << ZERO_CROSS_BITS);
}

bool command(const String &name, const String &value) {
    const float number = value.toFloat();
    const bool on = value == "on" || value == "1";
    if (name == "knob")
        plant.knob = constrain(number, 0.0f, 1.0f);
    else if (name == "basket" && (value == "none" || value == "coffee" || value == "blind"))
        plant.setBasket(value == "none" ? Plant::Basket::None : value == "coffee" ? Plant::Basket::Coffee : Plant::Basket::Blind);
    else if (name == "grind")
        plant.grind = constrain(number, 0.1f, 20.0f);
    else if (name == "temp")
        plant.setTemperature(constrain(number, 0.0f, 200.0f));
    else if (name == "brew")
        brewSwitch = on;
    else if (name == "steam")
        steamSwitch = on;
    else if (name == "tank")
        plant.tankEmpty = !on;
    else if (name == "stuck")
        plant.heaterStuck = on;
    else if (name == "mains")
        setMains(on);
    else if (name == "probe" && (value == "ok" || value == "open" || value == "silent"))
        thermocouple = value == "ok" ? Thermocouple::Ok : value == "open" ? Thermocouple::Open : Thermocouple::Silent;
    else if (name == "adc")
        adcAnswers = on;
    else if (name == "range")
        sensorRangeBar = constrain(number, 1.0f, 100.0f);
    else if (name == "report")
        reportEveryMs = static_cast<uint32_t>(number);
    else if (name == "restart") {
        pairOnBoot = value == "pair" ? PAIR_ON_BOOT : 0;
        ESP.restart();
    } else
        return false;
    return true;
}

// One line "!name value" a command; answered with "@ok" or "@bad" and the line.
void readPort() {
    static String line;
    static bool ours = false, start = true;
    while (__real__ZN5HWCDC9availableEv(&Serial) > 0) {
        const char c = static_cast<char>(__real__ZN5HWCDC4readEv(&Serial));
        if (start && c == '!') {
            ours = true;
            line = "";
        } else if (ours && (c == '\n' || c == '\r')) {
            const int space = line.indexOf(' ');
            const bool done = space > 0 && command(line.substring(0, space), line.substring(space + 1));
            say("%s %s", done ? "@ok" : "@bad", line.c_str());
            ours = false;
        } else if (ours && line.length() < 60)
            line += c;
        else if (!ours && c != '\n' && c != '\r')
            xQueueSend(passedOn, &c, 0);
        start = c == '\n' || c == '\r';
    }
}

[[noreturn]] void plantTask(void *) {
    TickType_t lastWake = xTaskGetTickCount();
    int64_t last = esp_timer_get_time();
    int64_t reportSpan = 0;
    int64_t reportOn[OUTPUTS] = {};
    while (true) {
        xTaskDelayUntil(&lastWake, pdMS_TO_TICKS(STEP_MS));
        int64_t on[OUTPUTS] = {};
        portENTER_CRITICAL(&lock);
        const int64_t now = esp_timer_get_time();
        for (int i = 0; i < OUTPUTS; i++) {
            outputs[i].account(now);
            on[i] = outputs[i].onUs;
            outputs[i].onUs = 0;
        }
        portEXIT_CRITICAL(&lock);
        const int64_t span = now - last;
        last = now;

        Plant::Inputs in;
        in.heater = static_cast<float>(on[HEATER]) / span;
        in.pump = static_cast<float>(on[PUMP]) / span;
        in.valve = on[VALVE] * 2 > span;
        plant.step(span / 1e6f, in);
        probeC = plant.probe();
        pressureBar = plant.bar();

        readPort();
        reportSpan += span;
        for (int i = 0; i < OUTPUTS; i++)
            reportOn[i] += on[i];
        if (reportEveryMs > 0 && reportSpan >= reportEveryMs * 1000LL) {
            float duty[OUTPUTS] = {};
            for (int i = 0; i < OUTPUTS; i++) {
                duty[i] = static_cast<float>(reportOn[i]) / reportSpan;
                reportOn[i] = 0;
            }
            reportSpan = 0;
            report(duty);
        }
    }
}

} // namespace

extern "C" void __wrap__Z5setupv() {
    outputPins[HEATER] = BOARD.heaterPin;
    outputPins[PUMP] = BOARD.pumpPin;
    outputPins[VALVE] = BOARD.valvePin;
    outputPins[ALT] = BOARD.altPin;
    // "restart pair": the steam switch is held while the controller starts, which opens its pairing window.
    steamSwitch = esp_reset_reason() == ESP_RST_SW && pairOnBoot == PAIR_ON_BOOT;
    pairOnBoot = 0;
    passedOn = xQueueCreate(64, sizeof(char));
    xTaskCreate(plantTask, "testbench", 6144, nullptr, 2, nullptr);
    __real__Z5setupv();
    steamSwitch = false;
}
