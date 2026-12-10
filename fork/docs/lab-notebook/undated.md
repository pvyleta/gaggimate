# Lab notebook: undated

What was measured, seen or decided on undated, on the machine, the bench or the PC, as it was recorded at the time. The reference docs in `fork/docs/` say how things are now.

### L-015

- **Section:** 2.2 Parts on the board
- **Status:** VERIFIED (topology), BENCH (polarity)

Zero-cross detector: mains through two 220 k resistors (R20, R21) into bridge B1, then (through R15 and transistor Q10) the LED of optocoupler OK1. OK1's output goes to PA0 with a 10 k pull-up (R14) to 3.3 V. The pulse polarity was not worked out from the netlist.

**Source:** `.sch` nets `AC_P`, `AC_N`, `N$36`, `N$37`, `N$44`, `N$45`, `N$7`, `PA0`

### L-127

- **Section:** 5.3 Drivers and libraries
- **Status:** VERIFIED (library, build), BENCH (behaviour on the chip)

ADS1015 support, checked in `robtillaart/ADS1X15` 0.5.4 (the version in `.pio/libdeps`, pinned by `^0.5.2`). The `ADS1015` class sets `_bitShift = 4`, so `getValue()` returns the 12-bit result and +/-6.144 V full scale is 2047 counts (about 3 mV per count). Data-rate codes 0 to 7 are 128, 250, 490, 920, 1600, 2400, 3300, 3300 SPS (ADS111x: 8, 16, 32, 64, 128, 250, 475, 860). Same address 0x48, same single-shot request path, same `isReady()`. Patched in `ADSAdc.h/.cpp` behind `-DGM_ADC_ADS1015`: `ADC_STEP` 6.144 / 2047, code 3 (920 SPS, about 1.09 ms), `ADC_CONVERSION_WAIT_US` unchanged at 1400. Compiles; not run against a real ADS1015. Side effects: resolution about 0.012 bar per count (was about 0.0005), and `PressureSensor::_adc_floor` truncates 0.5 V to 166 counts (166.6 exact), a worst case of about 0.007 bar of offset.

**Source:** `ADS1X15.cpp:256-289,569-616,678-725`, `README.md:284-293`, `ADSAdc.h:13-35`, `PressureSensor.cpp:8-9`

### L-140

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (code), BENCH (the scale reporting "not detected")

Scale, ToF and LED on this build need no change for a machine without them. The hardware scale is always created from the config's J8 pins and detects itself at boot: if the HX711 data lines never go ready, or fail the GM-249 check (data line released after the 25th clock in at least 4 of 5 warm-up reads, and non-zero data), it logs and disables itself, and the display sees no hardware scale. The ToF distance sensor and the LED controller live on the 4-pin peripheral port, which the V3 config disables (`sunriseSdaPin`, `sunriseSclPin` = 0), and add-on probing is compiled out on the STM32. **Do not set unused pins to 0 without checking the code:** 0 means "unused" only where the code tests `!= 0`, and on the BlackPill digital pin 0 is PA0, the zero-cross input. `HardwareScale` does not test its pins, so its J8 pins must stay as they are.

**Source:** `GaggiMateController.cpp:118-147`, `peripherals/HardwareScale.cpp:45-101`, `variant_BLACKPILL_F411CE.cpp:17-18`
