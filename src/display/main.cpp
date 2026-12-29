#include "main.h"
#include <display/util/PsramWsBuffer.h>
#ifdef GM_BENCH_MEM
#include <BenchMem.h>
#endif

#ifndef GAGGIMATE_HEADLESS
#include <lvgl.h>
#endif

Controller controller;

void setup() {
#ifdef GM_BENCH_MEM
    benchMemStart();
#else
    heap_caps_malloc_extmem_enable(MALLOC_PSRAM_FROM); // before the screen, Wi-Fi and Bluetooth start
#endif
    Serial.begin(115200);
    controller.setup();
}

void loop() {
    controller.loop();
    delay(50);
}
