# 10. Display: the owner's generic ESP32-S3 N16R8 module

- **Status:** Accepted; amended by [ADR 47](0047-a-wide-touch-display-replaces-the-module.md)
- **Date:** 2026-12-05
- **Decided by:** Owner (asked), Assistant (did)
- **Was:** D-10 in the ledger

## Context

The owner's machine already has a headless module on the J1 cable: a generic ESP32-S3-WROOM-1 N16R8 development board
with a separate micro SD reader, which ran Gaggiuino's headless firmware (L-135). GaggiMate's headless build exists
upstream, but its pins fit GaggiMate's own headless board: the UART on GPIO43 and GPIO44 and the SD card on GPIO39 to
42. The module is wired differently. Until then the plan had been a new square touch display (the old D-02 and D-05, see
the [README](README.md)), which [ADR 11](0011-goal-a-drop-in-software-swap.md) shelved.

## Decision

The display is the owner's module, with its wiring as it is. `env:display-headless-n16r8` sets the UART to GPIO17 (TX)
and GPIO18 (RX) and the SD pins to 10 to 13. `HeadlessDriver.h` reads the pins from `GM_HEADLESS_*_PIN` flags, whose
defaults are upstream's values.

## Consequences

The stock envs are unchanged. A stock headless image would use the wrong pins and cut the link to the controller (R-17,
[gaggimate.md](../architecture/gaggimate.md#5-updates-from-the-web-ui)). When this was decided it was built and not run
on hardware; the pad names on the SD breakout and the 1-bit SD reading were UNVERIFIED (L-135). The module is described
in [module.md](../hardware/module.md).
