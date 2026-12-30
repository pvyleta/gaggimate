// Host shim for esp_rom_sys.h.
#pragma once

static inline int esp_rom_get_reset_reason(int cpu) {
    (void)cpu;
    return 1; // power-on
}
