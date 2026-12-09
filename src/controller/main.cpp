#include "main.h"
#include "ControllerConfig.h"
#include "GaggiMateController.h"

GaggiMateController controller(BUILD_GIT_VERSION);

#ifdef GM_PLATFORM_STM32
#include <gm_fault_traps.h>
#include <gm_postmortem.h>
#include <gm_task_watchdog.h>
#include <gm_zero_cross.h>
#ifdef GM_STM32_SLOTS
#include <gm_slots.h>
#endif
#ifdef GM_STM32_DIAG
#include <gm_diag.h>
#endif

// STM32duino does not run loop() as a task, so start FreeRTOS here and run the controller in a task with the 8 KB stack
// the ESP32 Arduino loop task has. Everything that uses the kernel (critical sections, tasks, timers) must run after the
// scheduler starts: before that, vPortEnterCritical() would leave interrupts masked for good.
static void controllerTask(void *) {
    // The task watchdog (gm_task_watchdog.h) gives setup() 15 s; the loop's first mark ends start-up, after which the heater,
    // thermocouple, ADC and pump tasks that setup() created must each have marked within their own timeout.
    controller.setup();
    controller.watchSwitchTasks(); // T-83: before the loop's first mark, which starts the switch tasks' timeouts
    for (;;) {
        controller.loop();
#ifdef GM_HEATER_RISE_GUARD
        // Holds the outputs off while a stop is latched, and, with GM_HEATER_RISE_TRIP (shelved, off), stops a heater that runs
        // hard while the boiler's reading does not rise (T-77, T-95).
        controller.checkHeaterRise(millis());
#endif
        controller.checkPressureReading(); // pressure sensor error when the reading has been stale for 1 s (T-72)
        gm_task_alive(task_watchdog::TASK_LOOP);
        // The pump's gate is already off when the zero-cross stops; this stops the other outputs and tells the module (T-71).
        // It runs here and not in the tick interrupt because it logs and sends over J1.
        if (gm_zero_cross_take_fault())
            controller.zeroCrossShutdown();
#ifdef GM_STM32_SLOTS
        gm_slots_poll(controller.slotConfirmReady(millis())); // confirms a trial image 60 s after boot, module in contact
#endif
        gm_log_burst_send(); // sends the next lines of a held burst (the `S` dump), as many as the USB queue takes; never waits
#ifdef GM_STM32_TEST_FAULT
        gm_test_fault_poll(); // a fault on purpose for bench tests (gm_postmortem.h); not in a normal build
#endif
    }
}

void setup() {
    // Outputs off before anything else. After reset these pins float (PA15 is JTDI with a pull-up), and the controller does
    // not configure them until the end of its 5 s boot grace. The fault paths drive the same list (stm32_failsafe.cpp).
    for (const GaggiuinoV3Output &out : GAGGIUINO_V3_OUTPUTS) {
        digitalWrite(out.pin, out.onLevel ? LOW : HIGH);
        pinMode(out.pin, OUTPUT);
    }
    gm_postmortem_boot();    // takes and clears the reset flags and the last stop's record before anything can stop again
    gm_fault_traps_enable(); // null pointers, division by zero, code in RAM and stack overflows fault from here on
    Serial.begin(115200);    // USB CDC on the BlackPill's USB-C port
    xTaskCreate(controllerTask, "loop", 8192, nullptr, 1, nullptr);
    gm_task_watchdog_start(); // starts IWatchdog; from here on only the supervisor task reloads it
    gm_postmortem_start();    // low-priority task that reports the reset cause and the last stop when a terminal opens
#ifdef GM_STM32_DIAG
    gm_diag_start(); // low-priority task that logs stack, heap, ADC and watchdog numbers; not watched, never waits for USB
#endif
    vTaskStartScheduler();
}

void loop() {} // never reached

#else

void setup() {
    Serial.begin(115200);
    controller.setup();
}

void loop() { controller.loop(); }

#endif

#if defined(GM_PLATFORM_STM32) && defined(GM_STM32_SLOTS)
// Asked by the OTA channel's receiver before it resets into the bootloader (docs/fork/STM32-PORT.md 13.6). Last in the file,
// so that it does not shift the stock build's lines above it.
bool gm_slots_prepare_update() { return controller.slotEnterUpdate(); }
#endif
