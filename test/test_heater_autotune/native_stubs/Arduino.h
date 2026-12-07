#pragma once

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
