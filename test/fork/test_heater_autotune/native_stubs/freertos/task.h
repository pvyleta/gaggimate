#pragma once

#include <freertos/FreeRTOS.h>

inline int xTaskCreate(void (*)(void *), const char *, uint32_t, void *, int, xTaskHandle *) { return 1; }
