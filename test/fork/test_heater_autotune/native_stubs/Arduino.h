#pragma once

// [env:native] puts this directory on the include path of every suite, ahead of test_puckflow_latch's empty
// Arduino.h. Other suites (test_heater_coordinator, test_simple_pid_rate) declare their own millis(), constrain(),
// PI and ESP_LOGV, so this header stays empty unless test_heater_autotune asks for its contents.
#ifdef GM_TEST_HEATER_AUTOTUNE_STUBS

#include <cstddef>
#include <cstdint>

constexpr int OUTPUT = 1;
constexpr int LOW = 0;
constexpr int HIGH = 1;
constexpr float PI = 3.14159265358979323846f;

template <typename T, typename L, typename H> constexpr T constrain(T value, L low, H high) {
    return value < low ? low : value > high ? high : value;
}

unsigned long millis();
unsigned long micros();
void pinMode(uint8_t pin, int mode);
void digitalWrite(uint8_t pin, int value);

#define ESP_LOGV(...) ((void)0)
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
#define ESP_LOGE(...) ((void)0)

#endif // GM_TEST_HEATER_AUTOTUNE_STUBS
