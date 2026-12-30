// STM32 port: out-of-line parts of esp_compat.h: the yield() and _write() overrides, the ESP and Wire1 objects and the LEDC
// calls. gm_log, which the ESP_LOGx macros call, is the runtime library's (fork/stm32/lib/runtime/src/gm_usb_log.cpp).
#include "esp_compat.h"

GmEsp ESP;
GmTwoWire Wire1;

namespace {
struct LedcChannel {
    uint8_t pin;
    bool attached;
    uint32_t duty;
};
LedcChannel ledcChannels[16]; // as many as the ESP32 has
} // namespace

void ledcSetup(uint8_t, uint32_t, uint8_t) {}

void ledcAttachPin(uint8_t pin, uint8_t channel) {
    LedcChannel &c = ledcChannels[channel % 16];
    c.pin = pin;
    c.attached = true;
    pinMode(pin, OUTPUT);
    analogWrite(pin, c.duty);
}

// Before the channel has a pin the duty is only kept, as on the ESP32.
void ledcWrite(uint8_t channel, uint32_t duty) {
    LedcChannel &c = ledcChannels[channel % 16];
    c.duty = duty;
    if (c.attached)
        analogWrite(c.pin, duty);
}

// Replaces the core's empty weak yield(). The core's delay() loops on it until the time is up, so each pass sleeps one tick
// instead of spinning. From an interrupt, or before the scheduler runs, it stays a no-op like the original.
extern "C" void yield(void) {
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING && __get_IPSR() == 0)
        vTaskDelay(1);
}

// newlib's stdio needs a _write to link. The core's weak one (Print.cpp) sends stdout and stderr to the debug UART with a
// polled, blocking write, and is linked only when something calls a Print member such as Serial.println(); the log does not
// (gm_usb_try_write queues bytes directly). Nothing in the controller prints to stdout, but a write there would wait on a UART
// and, in this build, could disturb the display link. This strong definition replaces the core's and discards the output.
extern "C" int _write(int, char *, int length) { return length; }
