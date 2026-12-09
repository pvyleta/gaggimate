#ifndef DIGITALINPUT_H
#define DIGITALINPUT_H

#include <Arduino.h>
#ifdef GM_PLATFORM_STM32
#include <gm_task_watchdog_logic.h> // STM32 port: task_watchdog::Task, for watchAs()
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
    // STM32 port (T-83): the task watchdog's slot this input's task marks after each pass. Set before setup(); an input
    // that is not set is not watched.
    void watchAs(task_watchdog::Task task) { _watchdogTask = task; }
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
    task_watchdog::Task _watchdogTask = task_watchdog::TASK_COUNT;
#endif

    const char *LOG_TAG = "Heater";
    static void loopTask(void *arg);
};

#endif // DIGITALINPUT_H
