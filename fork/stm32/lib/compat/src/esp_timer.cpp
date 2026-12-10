// STM32 port: esp_timer on a STM32duino HardwareTimer plus a service task.
//
// ESP-IDF's esp_timer (ESP_TIMER_TASK dispatch) runs callbacks on a task, microseconds after they are due. The
// controller uses it for the ADS ADC schedule: one-shots of about 100 us to 1.4 ms, restarted from the ADC task.
// Here one hardware timer is armed for the earliest deadline; its interrupt wakes a high priority task that runs
// every due callback, so callbacks keep running in task context like on the ESP32.
#include "esp_compat.h"
#include "gm_esp_timer_logic.h"
#include <HardwareTimer.h>

// TIM3 is a 16-bit general-purpose timer that the STM32duino core leaves free unless Servo, tone() or analogWrite()
// are used on its pins; the controller uses none of them. The core's own microsecond clock is a different timer.
#ifndef GM_ESP_TIMER_INSTANCE
#define GM_ESP_TIMER_INSTANCE TIM3
#endif

namespace {
constexpr size_t MAX_TIMERS = 4;
// The slots are read and written only in a critical section. end() only grows, and the service loop reads it without one.
gm_esp_timer::Table<MAX_TIMERS> timers;
HardwareTimer *hw = nullptr;
TaskHandle_t serviceTask = nullptr;

// 64-bit microseconds from the 32-bit micros(). Must be called more often than every 71 minutes, which the ADC does.
uint32_t clockHigh = 0;
uint32_t clockLast = 0;

// Program the hardware timer for the earliest armed deadline, or stop it. Call with interrupts masked.
void rearm() {
    const int64_t earliest = timers.earliest();
    hw->pause();
    if (earliest == gm_esp_timer::NEVER)
        return;
    int64_t wait = earliest - esp_timer_get_time();
    if (wait < 1)
        wait = 1;
    hw->setCount(0);
    // The core computes overflow * (timer clock / 1 MHz) in 32 bits; at TIM3's 100 MHz that overflows past about 42 s.
    hw->setOverflow(static_cast<uint32_t>(wait > 40000000LL ? 40000000LL : wait), MICROSEC_FORMAT);
    // setOverflow() forces an update event while the timer is stopped, which leaves the update flag set, and resume() only
    // enables the interrupt. Without this the interrupt fires at once and the service task spins until the deadline.
    LL_TIM_ClearFlag_UPDATE(GM_ESP_TIMER_INSTANCE);
    hw->resume();
}

void onHardwareTimer() {
    hw->pause(); // one-shot
    BaseType_t woken = pdFALSE;
    if (serviceTask != nullptr)
        vTaskNotifyGiveFromISR(serviceTask, &woken);
    portYIELD_FROM_ISR(woken);
}

void serviceLoop(void *) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        for (size_t i = 0; i < timers.end(); ++i) {
            void (*callback)(void *) = nullptr;
            void *arg = nullptr;
            vPortEnterCritical();
            const bool due = gm_esp_timer::takeDue(timers.at(i), esp_timer_get_time, callback, arg);
            vPortExitCritical();
            if (due)
                callback(arg);
        }
        vPortEnterCritical();
        rearm();
        vPortExitCritical();
    }
}
} // namespace

int64_t esp_timer_get_time() {
    const uint32_t primask = __get_PRIMASK();
    __disable_irq();
    uint32_t now = micros();
    // The core builds micros() from the tick count plus the SysTick down-counter, so with SysTick's interrupt masked (every
    // critical section, and this one) it can step back by about a millisecond. That is not a 71 minute wrap: only a jump
    // of less than half the range that lands below the last value is.
    if (static_cast<int32_t>(now - clockLast) < 0)
        now = clockLast;
    else if (now < clockLast)
        ++clockHigh;
    clockLast = now;
    const uint64_t value = (static_cast<uint64_t>(clockHigh) << 32) | now;
    __set_PRIMASK(primask);
    return static_cast<int64_t>(value);
}

namespace {
// The hardware timer and the task, once. A failed task creation leaves serviceTask null, so the next call tries again.
bool startService() {
    if (hw == nullptr) {
        hw = new HardwareTimer(GM_ESP_TIMER_INSTANCE);
        hw->attachInterrupt(onHardwareTimer);
    }
    // Above every control task, the display link and the ADC task included, and below only the task watchdog's supervisor
    // (fork/stm32/lib/runtime/src/gm_task_watchdog.cpp): callbacks hold the ADC schedule.
    if (serviceTask == nullptr &&
        xTaskCreate(serviceLoop, "esp_timer", 1024, nullptr, configMAX_PRIORITIES - 2, &serviceTask) != pdPASS)
        serviceTask = nullptr;
    return serviceTask != nullptr;
}
} // namespace

esp_err_t esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *out) {
    // Callbacks run on the task only; ESP_TIMER_ISR is refused, not run as something else.
    if (args == nullptr || args->callback == nullptr || out == nullptr || args->dispatch_method != ESP_TIMER_TASK)
        return ESP_FAIL;
    // Two tasks creating at once must not both start the service. A critical section cannot hold a task creation.
    vTaskSuspendAll();
    esp_timer *timer = nullptr;
    if (startService()) {
        vPortEnterCritical();
        timer = timers.claim(args->callback, args->arg);
        vPortExitCritical();
    }
    xTaskResumeAll();
    if (timer == nullptr)
        return ESP_FAIL;
    *out = timer;
    return ESP_OK;
}

esp_err_t esp_timer_start_once(esp_timer_handle_t timer, uint64_t delayUs) {
    if (timer == nullptr || hw == nullptr)
        return ESP_FAIL;
    vPortEnterCritical();
    const bool used = timer->used;
    if (used) {
        timer->deadline = esp_timer_get_time() + static_cast<int64_t>(delayUs);
        timer->armed = true;
        rearm();
    }
    vPortExitCritical();
    return used ? ESP_OK : ESP_FAIL;
}

esp_err_t esp_timer_stop(esp_timer_handle_t timer) {
    if (timer == nullptr || hw == nullptr)
        return ESP_FAIL;
    vPortEnterCritical();
    const bool used = timer->used;
    if (used) {
        timer->armed = false;
        rearm();
    }
    vPortExitCritical();
    return used ? ESP_OK : ESP_FAIL;
}

esp_err_t esp_timer_delete(esp_timer_handle_t timer) {
    if (timer == nullptr || hw == nullptr)
        return ESP_FAIL;
    vPortEnterCritical();
    const bool used = timer->used;
    if (used) {
        gm_esp_timer::release(*timer);
        rearm();
    }
    vPortExitCritical();
    return used ? ESP_OK : ESP_FAIL;
}

#ifdef GM_STM32_DIAG
// For gm_diag_adc_woke(): read by the one task that arms the timer, right after it was woken, so the 64-bit read cannot tear.
int64_t gm_esp_timer_deadline(esp_timer_handle_t timer) { return timer == nullptr ? 0 : timer->deadline; }
#endif
