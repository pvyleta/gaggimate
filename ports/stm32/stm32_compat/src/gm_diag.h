#pragma once
// STM32 port, T-06: bring-up diagnostics. Built only with -DGM_STM32_DIAG, which env:controller-stm32-blackpill sets for now;
// without it nothing in this header exists and the build is the one of T-05. Every 10 s a task of its own (stm32_diag.cpp)
// logs, over USB CDC, each task's stack margin, the heap, the main stack, the ADC scheduling numbers and the longest gap
// between the task watchdog's marks. What each field means and which values are a problem: STM32-PORT.md section 10.
//
// For C++ translation units of env:controller-stm32-blackpill; callers guard it with GM_STM32_DIAG.
#ifdef GM_STM32_DIAG
#include <STM32FreeRTOS.h>
#include <atomic>
#include <stdint.h>

#include "esp_timer.h"

// Counters of the ADC task. Only ADSAdc::loopTask writes them (plain relaxed stores, no read-modify-write), the diagnostics
// task reads them. All count from boot; maxLateUs is the longest lateness since the diagnostics task last took it.
struct GmDiagAdc {
    std::atomic<uint32_t> conversions{0}; // samples delivered to the controller
    std::atomic<uint32_t> wakes{0};       // wake-ups of the ADC task caused by its timer
    std::atomic<uint32_t> lateWakes{0};   // wake-ups more than GM_DIAG_LATE_WAKE_US after the timer's deadline
    std::atomic<uint32_t> maxLateUs{0};   // the longest such lateness, microseconds; the diagnostics task resets it
    std::atomic<uint32_t> stalls{0};      // schedule stalls: a channel 10 ms or more behind, resynchronised (ADSAdc `_late`)
    std::atomic<uint32_t> errors{0};      // I2C and conversion errors (ADSAdc `_errors`)
};
extern GmDiagAdc gm_diag_adc;

// A wake-up counts as late when it comes more than this long after the deadline of the timer that caused it. The ADC period
// is 2 ms at 500 SPS and a conversion takes 1.4 ms to finish, so 1 ms is also about one kernel tick.
#ifndef GM_DIAG_LATE_WAKE_US
#define GM_DIAG_LATE_WAKE_US 1000
#endif

// One writer per counter, so a load and a store do. No lock, no atomic read-modify-write.
inline void gm_diag_bump(std::atomic<uint32_t> &counter, uint32_t by = 1) {
    counter.store(counter.load(std::memory_order_relaxed) + by, std::memory_order_relaxed);
}

// ADSAdc::loopTask, right after its timer woke it: how late was the wake-up. `timer` is the ADC's esp_timer.
void gm_diag_adc_woke(esp_timer_handle_t timer);
// The deadline of the last one-shot armed on `timer`, microseconds on esp_timer_get_time()'s clock; 0 if never armed.
int64_t gm_esp_timer_deadline(esp_timer_handle_t timer);

// Called by gm_xTaskCreate (esp_compat.h) for every task the project creates, so the diagnostics know their handles without
// any edit to the code that creates them. `stackBytes` is the stack as asked for, rounded up to whole words.
void gm_diag_register_task(TaskHandle_t handle, uint32_t stackBytes);

// Create the diagnostics task (priority 0, below every control task, not in the task watchdog's list). Call once from
// setup(), before vTaskStartScheduler().
void gm_diag_start();

#endif // GM_STM32_DIAG
