// Host shim for freertos/semphr.h: mutexes only.
#pragma once

#include "FreeRTOS.h"
#include <chrono>
#include <mutex>

typedef std::timed_mutex *SemaphoreHandle_t;

static inline SemaphoreHandle_t xSemaphoreCreateMutex() { return new std::timed_mutex; }
static inline SemaphoreHandle_t xSemaphoreCreateBinary() { return new std::timed_mutex; } // fork (#629): never taken there
static inline void vSemaphoreDelete(SemaphoreHandle_t mutex) { delete mutex; }
static inline BaseType_t xSemaphoreTake(SemaphoreHandle_t mutex, TickType_t wait) {
    if (wait == portMAX_DELAY) {
        mutex->lock();
        return pdTRUE;
    }
    return mutex->try_lock_for(std::chrono::milliseconds(wait)) ? pdTRUE : pdFALSE;
}
static inline BaseType_t xSemaphoreGive(SemaphoreHandle_t mutex) {
    mutex->unlock();
    return pdTRUE;
}
