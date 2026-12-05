// STM32 spike: out-of-line parts of esp_compat.h. Untested on hardware.
#include "esp_compat.h"

GmEsp ESP;
GmTwoWire gm_Wire1;

// Replaces the core's empty weak yield(). The core's delay() loops on it until the time is up, so each pass now sleeps one
// tick instead of spinning. From an interrupt, or before the scheduler runs, it stays a no-op like the original.
extern "C" void yield(void) {
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING && __get_IPSR() == 0)
        vTaskDelay(1);
}

void gm_log(char level, const char *tag, const char *fmt, ...) {
    // The log goes to the USB CDC port. With no terminal open a write can block, and this is called from the control
    // tasks, so drop the line instead. dtr() is true only while a host has the port open. (`if (!Serial)` would do the
    // same but USBSerial::operator bool() sleeps 10 ms on every call.)
#ifdef USBCON
    if (!Serial.dtr())
        return;
#endif
    char line[192];
    int used = snprintf(line, sizeof(line), "[%lu][%c][%s] ", static_cast<unsigned long>(millis()), level, tag);
    if (used < 0 || used >= static_cast<int>(sizeof(line)))
        return;
    va_list args;
    va_start(args, fmt);
    vsnprintf(line + used, sizeof(line) - used, fmt, args);
    va_end(args);
    Serial.println(line); // not serialised between tasks: lines from two tasks can interleave
}
