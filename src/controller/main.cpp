#include "main.h"
#include "ControllerConfig.h"
#include "GaggiMateController.h"

GaggiMateController controller(BUILD_GIT_VERSION);

#ifdef GM_PLATFORM_STM32
#include <IWatchdog.h>

// STM32duino does not run loop() as a task: start FreeRTOS ourselves and run the controller in one, with the 8 KB stack
// the ESP32 Arduino loop task has. Everything that uses the kernel (critical sections, tasks, timers) runs after the
// scheduler starts; before that a vPortEnterCritical() would leave interrupts masked for good.
static void controllerTask(void *) {
    // Started before setup() so a hang in it (the heater task is already running by the end of it) cannot go unwatched. The
    // 5 s boot grace and the hardware check fit well inside 12 s even at the slow end of the LSI clock's 17 to 47 kHz.
    IWatchdog.begin(12000000);
    controller.setup();
    // Spike placeholder: it only proves the loop task is still iterating. A real design must also check that the heater,
    // thermocouple and pump tasks are alive. 4 s nominal is 2.7 s at the fast end of the LSI range, still >> the 250 ms pass.
    IWatchdog.set(4000000);
    for (;;) {
        controller.loop();
        IWatchdog.reload();
    }
}

void setup() {
    // Outputs low before anything else. After reset these pins float (PA15 is JTDI with a pull-up), and the controller does
    // not configure them until the end of its 5 s boot grace.
    for (const uint8_t pin : {GAGGIUINO_V3_CONFIG.heaterPin, GAGGIUINO_V3_CONFIG.altPin, GAGGIUINO_V3_CONFIG.pumpPin,
                              GAGGIUINO_V3_CONFIG.valvePin}) {
        digitalWrite(pin, LOW);
        pinMode(pin, OUTPUT);
    }
    Serial.begin(115200); // USB CDC on the BlackPill's USB-C port
    xTaskCreate(controllerTask, "loop", 8192, nullptr, 1, nullptr);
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
