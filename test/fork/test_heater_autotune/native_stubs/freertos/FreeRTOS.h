#pragma once

#include <Arduino.h>

using TickType_t = uint32_t;
using xTaskHandle = void *;

constexpr uint32_t portTICK_PERIOD_MS = 1;
constexpr uint32_t configMINIMAL_STACK_SIZE = 128;

#define pdMS_TO_TICKS(ms) (ms)

void fakeAdvanceMillis(uint32_t milliseconds);

inline void vTaskDelay(uint32_t ticks) { fakeAdvanceMillis(ticks); }
inline TickType_t xTaskGetTickCount() { return static_cast<TickType_t>(millis()); }
inline void xTaskDelayUntil(TickType_t *lastWake, uint32_t increment) {
    fakeAdvanceMillis(increment);
    *lastWake += increment;
}
