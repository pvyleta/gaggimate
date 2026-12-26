#include "main.h"

#ifndef GAGGIMATE_HEADLESS
#include <lvgl.h>
#endif
#ifdef GM_WIDE_DISPLAY
#include <display/util/PsramWsBuffer.h>
#endif

Controller controller;
void memProbeBegin();
void memProbeLimit();

void setup() {
#ifdef GM_WIDE_DISPLAY
    memProbeLimit();
    heap_caps_malloc_extmem_enable(MALLOC_PSRAM_FROM); // before the screen, Wi-Fi and Bluetooth start
#endif
    Serial.begin(115200);
    memProbeBegin();
    controller.setup();
}

void loop() {
    controller.loop();
    delay(50);
}
