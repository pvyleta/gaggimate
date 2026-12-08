#include "main.h"

#ifndef GAGGIMATE_HEADLESS
#include <lvgl.h>
#endif
#ifdef GM_CONTROLLER_SLOTS
#include <display/core/ControllerSlots.h>
#endif

Controller controller;

void setup() {
    Serial.begin(115200);
    controller.setup();
#ifdef GM_CONTROLLER_SLOTS
    ControllerSlots::instance().start(controller); // SQ-02: bring the BlackPill to the build this module carries
#endif
}

void loop() {
    controller.loop();
#ifdef GM_CONTROLLER_SLOTS
    ControllerSlots::instance().loop(); // T-35: a held startup mode, once the update check has decided
#endif
    delay(50);
}
