#pragma once
// Host stand-in for test_frozen_link only: UartTransport's TX mutex, with one thread and nothing to lock.
#include <cstdint>

using SemaphoreHandle_t = void *;
#define portMAX_DELAY 0xFFFFFFFFu

inline SemaphoreHandle_t xSemaphoreCreateMutex() {
    static int mutex;
    return &mutex;
}
inline void vSemaphoreDelete(SemaphoreHandle_t) {}
inline int xSemaphoreTake(SemaphoreHandle_t, uint32_t) { return 1; }
inline int xSemaphoreGive(SemaphoreHandle_t) { return 1; }
