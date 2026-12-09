#ifndef DIGITALINPUT_H
#define DIGITALINPUT_H

#include <Arduino.h>
#ifdef GM_PLATFORM_STM32
// STM32 port: a watched input's task marks itself alive for the task watchdog. Included here, not in DigitalInput.cpp, so
// that the stock build's log calls there keep their line numbers.
#include <atomic>
#include <gm_task_watchdog.h>
#endif

constexpr int INPUT_CHECK_INTERVAL_MS = 100;

using input_callback_t = std::function<void(const bool state)>;

class DigitalInput {
  public:
    DigitalInput(uint8_t pin, const input_callback_t &callback, int debounce_count = 1, int release_debounce_count = 0);
    void setup();
    void loop();
    bool getState() const { return !_current_state; };
#ifdef GM_PLATFORM_STM32
    // STM32 port (T-83): the task watchdog's slot this input's task marks after each pass, from its next pass on; an input
    // that is not set is not watched. May be called while the task runs.
    void watchAs(task_watchdog::Task task) { _watchdogTask.store(task, std::memory_order_relaxed); }
#endif

  private:
    uint8_t _pin;
    uint8_t _debounce_count;
    uint8_t _release_debounce_count;
    uint8_t _stable_counter = 0;
    int _current_state = 2;
    int _last_state = 2;
    xTaskHandle taskHandle;
    input_callback_t _callback;
#ifdef GM_PLATFORM_STM32
    std::atomic<uint8_t> _watchdogTask{task_watchdog::TASK_COUNT}; // a task_watchdog::Task; TASK_COUNT: not watched
#endif

    const char *LOG_TAG = "Heater";
    static void loopTask(void *arg);
};

#endif // DIGITALINPUT_H
