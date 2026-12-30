// The STM32 controller's main, in place of upstream's src/controller/main.cpp (env:controller-stm32-blackpill builds this
// folder instead). What upstream's main does with the controller, setup() and then loop() for ever, runs here in a FreeRTOS
// task, with the fork's hooks around it. An addition to upstream's main has to be carried over by hand.
#include <ControllerConfig.h>
#include <GaggiMateController.h>
#include <GmControllerHooks.h>
#include <gm_failsafe.h>
#include <gm_fault_traps.h>
#include <gm_postmortem.h>
#include <gm_task_watchdog.h>
#include <gm_tasks.h>
#ifdef GM_STM32_SLOTS
#include <gm_slots.h>
#endif
#ifdef GM_STM32_DIAG
#include <gm_diag.h>
#endif
#include <version.h>

GaggiMateController controller(BUILD_GIT_VERSION);

// STM32duino does not run loop() as a task, so start FreeRTOS here and run the controller in a task (gm_tasks::LOOP).
// Everything that uses the kernel (critical sections, tasks, timers) must run after the
// scheduler starts: before that, vPortEnterCritical() would leave interrupts masked for good.
static void controllerTask(void *) {
    // The task watchdog (gm_task_watchdog.h) gives setup() 15 s; the loop's first mark ends start-up, after which the heater,
    // thermocouple, ADC and pump tasks that setup() created must each have marked within their own timeout.
    controller.setup();
    GmControllerHooks::setupDone(controller); // before the loop's first mark, which starts the switch tasks' timeouts
    for (;;) {
        controller.loop();
        GmControllerHooks::loopPass(controller);
    }
}

void setup() {
    // Outputs off before anything else. After reset these pins float (PA15 is JTDI with a pull-up), and the controller does
    // not configure them until the end of its 5 s boot grace. The fault paths drive the same list (gm_failsafe.cpp).
    for (const GaggiuinoV3Output &out : GAGGIUINO_V3_OUTPUTS) {
        digitalWrite(out.pin, out.onLevel ? LOW : HIGH);
        pinMode(out.pin, OUTPUT);
    }
    gm_postmortem_boot();    // takes and clears the reset flags and the last stop's record before anything can stop again
    gm_fault_traps_enable(); // null pointers, division by zero, code in RAM and stack overflows fault from here on
    Serial.begin(115200);    // USB CDC on the BlackPill's USB-C port
    if (!gm_tasks::create(gm_tasks::LOOP, controllerTask))
        gm_failsafe_stop(GM_FAULT_MALLOC); // no controller to run
    gm_task_watchdog_start();              // starts IWatchdog; from here on only the supervisor task reloads it
    gm_postmortem_start(); // low-priority task that reports the reset cause and the last stop when a terminal opens
#ifdef GM_STM32_DIAG
    gm_diag_start(); // low-priority task that logs stack, heap, ADC and watchdog numbers; not watched, never waits for USB
#endif
    vTaskStartScheduler();
}

void loop() {} // never reached

#ifdef GM_STM32_SLOTS
// Asked by the OTA channel's receiver before it resets into the bootloader (firmware-update.md 7.1).
bool gm_slots_prepare_update() { return GmControllerHooks::enterUpdate(controller); }
#endif
