#include "main.h"
#include <display/core/ResetReason.h>
#include <esp_core_dump.h>
#include <esp_log.h>
#include <esp_rom_sys.h>

#ifndef GAGGIMATE_HEADLESS
#include <lvgl.h>
#endif

Controller controller;

static void logResetReason() {
    const esp_reset_reason_t reason = esp_reset_reason();
    ESP_LOGI("main", "Reset reason: %s (%d), chip reset cause cpu0 %d, cpu1 %d", resetReasonName(reason), reason,
             static_cast<int>(esp_rom_get_reset_reason(0)), static_cast<int>(esp_rom_get_reset_reason(1)));

    // A dump stays in flash until the next crash overwrites it, so after any other reset it is from an older one.
    if (reason != ESP_RST_PANIC && reason != ESP_RST_INT_WDT && reason != ESP_RST_TASK_WDT && reason != ESP_RST_WDT)
        return;
    size_t address = 0;
    size_t size = 0;
    if (esp_core_dump_image_get(&address, &size) != ESP_OK || size == 0)
        return;
    // image_get() only checks the length; the summary parser follows offsets inside the dump, so a dump cut short by a
    // power loss has to fail its checksum first.
    esp_core_dump_summary_t summary;
    if (esp_core_dump_image_check() == ESP_OK && esp_core_dump_get_summary(&summary) == ESP_OK) {
        ESP_LOGI("main", "Core dump in flash: task %.*s, pc 0x%08x", static_cast<int>(sizeof(summary.exc_task)), summary.exc_task,
                 static_cast<unsigned>(summary.exc_pc));
    } else {
        ESP_LOGW("main", "Core dump in flash is damaged (%u bytes)", static_cast<unsigned>(size));
    }
}

void setup() {
    Serial.begin(115200);
    logResetReason();
    controller.setup();
}

void loop() {
    controller.loop();
    delay(50);
}
