#pragma once
// STM32 port: the stack size and priority of every task the fork creates, in one table, and the one way to create them.
// Upstream's tasks (lib/) are sized where they are created. For C++ translation units of the STM32 envs only.
#include <esp_compat.h>

namespace gm_tasks {

struct Task {
    const char *name;    // in the post-mortem's record of a stack overflow and in the diagnostics' stk record
    uint32_t stackBytes; // bytes, as ESP-IDF counts them (gm_xTaskCreate in esp_compat.h turns them into words)
    UBaseType_t priority;
};

// Highest priority first. Upstream's control tasks run at 0 and 1.
// The task watchdog's supervisor: it calls nothing deeper than the checker and IWatchdog.reload().
inline constexpr Task SUPERVISOR{"taskwdt", 768, configMAX_PRIORITIES - 1};
// The esp_timer service: above every control task, as its callbacks hold the ADC schedule, and below only the supervisor.
inline constexpr Task ESP_TIMER{"esp_timer", 1024, configMAX_PRIORITIES - 2};
// controller.setup() and loop(), with the 8 KB the ESP32 Arduino loop task has.
inline constexpr Task LOOP{"loop", 8192, 1};
// The post-mortem report. No printf, so little stack is used; the diagnostics' stk record shows what is.
inline constexpr Task POSTMORTEM{"postmortem", 1024, tskIDLE_PRIORITY};
// The diagnostics (GM_STM32_DIAG). No printf either; its own stk record shows what it uses.
inline constexpr Task DIAG{"diag", 2048, tskIDLE_PRIORITY};

// False if the task could not be created. Every caller says what happens then.
[[nodiscard]] inline bool create(const Task &task, TaskFunction_t entry, void *arg = nullptr, TaskHandle_t *handle = nullptr) {
    return gm_xTaskCreate(entry, task.name, task.stackBytes, arg, task.priority, handle) == pdPASS;
}

} // namespace gm_tasks
