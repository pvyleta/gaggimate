#pragma once
// STM32 port: force-included (-include) into every C++ translation unit of env:controller-stm32-blackpill.
//
// The controller sources were written for Arduino-ESP32 / ESP-IDF, where <Arduino.h> drags in the log macros and
// ESP-IDF FreeRTOS. This header supplies the subset they use, so the sources can stay as close to stock as possible.
#ifdef __cplusplus

#include <Arduino.h>
#include <STM32FreeRTOS.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "esp_timer.h"

// ---- Logging ---------------------------------------------------------------------------------------------------
// ESP builds run with CORE_DEBUG_LEVEL=3, so debug and verbose are compiled out; keep that.
void gm_log(char level, const char *tag, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
// A burst of lines from one task, kept and sent over the task's later passes instead of dropped. Between begin and end, the
// calling task's gm_log lines go to a 2 KB backlog (gm_usb_log.cpp); the task then calls gm_log_burst_send() once per pass,
// which queues as many whole lines as the USB transmit queue has room for and never waits. Until the backlog is empty, the
// task's other lines queue behind it, so the order holds. One task at a time; another task's begin is ignored and its lines go
// out directly. Used by the `S` status dump (GaggiMateController::handleSerialCommand), sent by the loop task
// (GmControllerHooks::loopPass()).
void gm_log_burst_begin();
void gm_log_burst_end();
void gm_log_burst_send();
#define ESP_LOGE(tag, fmt, ...) gm_log('E', tag, fmt, ##__VA_ARGS__)
#define ESP_LOGW(tag, fmt, ...) gm_log('W', tag, fmt, ##__VA_ARGS__)
#define ESP_LOGI(tag, fmt, ...) gm_log('I', tag, fmt, ##__VA_ARGS__)
#define ESP_LOGD(tag, fmt, ...)                                                                                                  \
    do {                                                                                                                         \
        if (0)                                                                                                                   \
            gm_log('D', tag, fmt, ##__VA_ARGS__);                                                                                \
    } while (0)
#define ESP_LOGV(tag, fmt, ...)                                                                                                  \
    do {                                                                                                                         \
        if (0)                                                                                                                   \
            gm_log('V', tag, fmt, ##__VA_ARGS__);                                                                                \
    } while (0)

// ---- FreeRTOS: where ESP-IDF and a plain Cortex-M port differ -------------------------------------------------------
// ESP-IDF counts task stacks in bytes; Cortex-M FreeRTOS counts words. The sources pass `configMINIMAL_STACK_SIZE * n`
// and a few literal sizes, so keep the ESP byte figures and convert at the call.
// Redefined because upstream's sources size their stacks in multiples of it, and the port's own value is a word count
// that would give them a fraction of the bytes. Only the C++ sources see this value; the kernel's C sources, which size the
// idle and timer tasks from it, keep the library's.
#undef configMINIMAL_STACK_SIZE
#define configMINIMAL_STACK_SIZE 768

#ifdef GM_STM32_DIAG
void gm_diag_register_task(TaskHandle_t handle, uint32_t stackBytes); // gm_diag.h, fork/stm32/lib/runtime/src/gm_diag.cpp
#endif
static inline BaseType_t gm_xTaskCreate(TaskFunction_t fn, const char *name, uint32_t stackBytes, void *arg, UBaseType_t priority,
                                        TaskHandle_t *handle) {
#ifdef GM_STM32_DIAG
    // Every task the project creates is entered in the diagnostics' list (gm_diag.h), whether or not its caller keeps the handle.
    TaskHandle_t created = nullptr;
    if (handle == nullptr)
        handle = &created;
#endif
    const configSTACK_DEPTH_TYPE words = static_cast<configSTACK_DEPTH_TYPE>((stackBytes + 3u) / 4u);
    const BaseType_t result = xTaskCreate(fn, name, words, arg, priority, handle);
#ifdef GM_STM32_DIAG
    if (result == pdPASS)
        gm_diag_register_task(*handle, (stackBytes + 3u) / 4u * 4u);
#endif
    return result;
}
// A macro, which nothing else can replace here: the kernel's xTaskCreate is an extern "C" function with the same name, a C++
// overload would be picked only by the argument types, and a linker --wrap would also catch the kernel's own timer task,
// whose depth is already in words. It stands after gm_xTaskCreate, which calls the kernel's.
#define xTaskCreate(fn, name, stackBytes, arg, priority, handle) gm_xTaskCreate(fn, name, stackBytes, arg, priority, handle)
// ESP-IDF's, not the kernel's. One core: the "pinned to core" argument means nothing.
static inline BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char *name, uint32_t stackBytes, void *arg,
                                                 UBaseType_t priority, TaskHandle_t *handle, BaseType_t core) {
    (void)core;
    return gm_xTaskCreate(fn, name, stackBytes, arg, priority, handle);
}

#if (tskKERNEL_VERSION_MAJOR * 1000 + tskKERNEL_VERSION_MINOR) < 10004
// xTaskDelayUntil arrived in FreeRTOS 10.4.
static inline BaseType_t xTaskDelayUntil(TickType_t *previousWakeTime, TickType_t increment) {
    vTaskDelayUntil(previousWakeTime, increment);
    return pdTRUE;
}
#endif

// Arduino-ESP32's delay() is vTaskDelay(), so other tasks run meanwhile. STM32duino's delay() spins on yield(), an empty weak
// function, so inside a task it would burn the CPU for the whole wait (the loop task alone waits 250 ms per pass).
// esp_compat.cpp overrides yield() to sleep one tick, which turns delay() into a sleeping wait.

// ESP-IDF's spinlock critical section is portMUX_TYPE + portENTER_CRITICAL(&mux). On one core that is just the kernel's
// critical section (BASEPRI). That also masks the zero-cross interrupt (EXTI priority 6, below the syscall ceiling), so a
// zero-cross edge waits for the end of a critical section. The HX711 read holds one for about 100 us, which only delays a
// whole-half-cycle skip decision by that much.
// The mux is only type-checked: a spinlock keeps the other core out, and there is none, so every critical section is the
// same one. The default argument serves the kernel's own taskENTER_CRITICAL(), which expands to portENTER_CRITICAL().
struct portMUX_TYPE {
    uint8_t unused;
};
#define portMUX_INITIALIZER_UNLOCKED {0}
static inline void gm_enter_critical(portMUX_TYPE *mux = nullptr) {
    (void)mux;
    vPortEnterCritical();
}
static inline void gm_exit_critical(portMUX_TYPE *mux = nullptr) {
    (void)mux;
    vPortExitCritical();
}
#undef portENTER_CRITICAL
#undef portEXIT_CRITICAL
#define portENTER_CRITICAL(...) gm_enter_critical(__VA_ARGS__)
#define portEXIT_CRITICAL(...) gm_exit_critical(__VA_ARGS__)

// ---- Interrupts ---------------------------------------------------------------------------------------------------
// STM32 core 3 follows ArduinoCore-API: attachInterrupt() takes the PinStatus enum, while the PSM library (zero-cross pump
// dimming) passes the mode as an int, as every Arduino-ESP32 and core 2 sketch does.
static inline void attachInterrupt(pin_size_t pin, voidFuncPtr callback, int mode) {
    attachInterrupt(pin, callback, static_cast<PinStatus>(mode));
}

// ---- I2C ----------------------------------------------------------------------------------------------------------
// The core declares only Wire, so Wire1 is the port's own object. The sources call `Wire1.begin(sda, scl, clockHz)`
// (Arduino-ESP32) and hand `&Wire1` to the ADS1X15 driver. STM32duino's TwoWire takes its pins from setSDA/setSCL. The
// BlackPill's SDA/SCL are I2C1 (PB7/PB6), so this is the one bus.
#if __has_include(<Wire.h>) // only in translation units whose library can see the Wire library (the NayrodPID code cannot)
#include <Wire.h>
class GmTwoWire : public TwoWire {
  public:
    GmTwoWire() : TwoWire() {}
    using TwoWire::begin;
    // Both callers pass (uint8_t pin, uint8_t pin, uint32_t clock): ControllerConfig's pins, ADSAdc's pins and ADC_I2C_CLOCK_HZ.
    // The pins are uint8_t on purpose: with int pins this overload needs a promotion where TwoWire::begin(uint8_t address, bool,
    // bool) needs none, so ISO C++ finds the pair ambiguous (GCC picks this one, with a warning at each call). An exact match on
    // all three is not ambiguous.
    bool begin(uint8_t sda, uint8_t scl, uint32_t clockHz) {
        setSDA(sda);
        setSCL(scl);
        TwoWire::begin();
        setClock(clockHz);
        return true;
    }
};
extern GmTwoWire Wire1;
#endif

// ---- UART ---------------------------------------------------------------------------------------------------------
// The sources' default port for the display link is Serial1 (GaggiMateServer::enableUart()). On this board J1 is USART2
// (PA2/PA3), and Serial is the USB port.
#define Serial1 Serial2

// ---- LEDC ---------------------------------------------------------------------------------------------------------
// Arduino-ESP32's PWM channels, as PwmLight uses them. analogWrite() runs the pin's timer channel instead, 8 bit by default,
// at the core's frequency; the frequency and resolution asked for are not used.
void ledcSetup(uint8_t channel, uint32_t frequency, uint8_t resolution);
void ledcAttachPin(uint8_t pin, uint8_t channel);
void ledcWrite(uint8_t channel, uint32_t duty);

// ---- ESP / heap ---------------------------------------------------------------------------------------------------
class GmEsp {
  public:
    [[noreturn]] void restart() { NVIC_SystemReset(); }
};
extern GmEsp ESP;

#define MALLOC_CAP_DEFAULT 0u
#define MALLOC_CAP_INTERNAL 0u
static inline size_t heap_caps_get_free_size(uint32_t) { return xPortGetFreeHeapSize(); }
// NOT the largest block: this returns all the free heap, so the status dump's "Fragmentation" always reads 0 % here. The heap
// is newlib's, which cannot say what its largest block is, and probing it with malloc would end in the fail-safe stop
// (the malloc-failed hook, STM32FreeRTOSConfig.h).
static inline size_t heap_caps_get_largest_free_block(uint32_t) { return xPortGetFreeHeapSize(); }
static inline size_t heap_caps_get_total_size(uint32_t) { return configTOTAL_HEAP_SIZE; }

#endif // __cplusplus
