#pragma once
// STM32 spike: the slice of ESP-IDF's esp_timer the controller uses (ADSAdc one-shots, esp_timer_get_time).
// Callbacks run on a service task, like ESP_TIMER_TASK. Untested on hardware.
#include <cstdint>

using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0;
constexpr esp_err_t ESP_FAIL = -1;

using esp_timer_cb_t = void (*)(void *);

enum esp_timer_dispatch_t { ESP_TIMER_TASK, ESP_TIMER_ISR };

struct esp_timer_create_args_t {
    esp_timer_cb_t callback;
    void *arg;
    esp_timer_dispatch_t dispatch_method;
    const char *name;
    bool skip_unhandled_events;
};

struct esp_timer;
using esp_timer_handle_t = esp_timer *;

// Microseconds since boot, 64 bit (the Arduino micros() wraps every 71 minutes).
int64_t esp_timer_get_time();
esp_err_t esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *out);
esp_err_t esp_timer_start_once(esp_timer_handle_t timer, uint64_t delayUs);
esp_err_t esp_timer_stop(esp_timer_handle_t timer);
esp_err_t esp_timer_delete(esp_timer_handle_t timer);
