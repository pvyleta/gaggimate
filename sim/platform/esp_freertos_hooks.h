#pragma once
#include "esp_err.h"

// The simulator has no idle task, so no hook can be registered.
using esp_freertos_idle_cb_t = bool (*)();
inline esp_err_t esp_register_freertos_idle_hook_for_cpu(esp_freertos_idle_cb_t, unsigned) { return ESP_FAIL; }
