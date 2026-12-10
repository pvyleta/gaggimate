# 8. Skip board detection in the Gaggiuino V3 build

- **Status:** Accepted; amended by [ADR 30](0030-remove-the-boot-time-hardware-check.md)
- **Date:** 2026-12-05
- **Decided by:** Owner (chose), Assistant (did)
- **Was:** D-08 in the ledger

## Context

At start, upstream's `detectBoard()` reads a voltage divider on GPIO11 and GPIO40 that GaggiMate's own boards carry and
takes the config whose ID matches. The V3 board has no such divider, so on it detection finds no match and the
controller restarts for ever (L-112). Two ways were open. The first was to fit a divider for board ID 7 (about 750 mV, a
window of 700 to 799 mV) on the ESP32 adapter that the plan then used, which is hardware. The second was to patch
`detectBoard()` to skip detection. The owner first picked the divider and then switched to the patch in the same
session.

## Decision

When built with `-DGAGGIUINO_V3`, the controller skips board detection and uses the fixed V3 config, after a hardware
check (L-129): the MAX31855 must return well-formed frames and the ADC must answer. The skip was first written for the
ESP32 adapter, and the STM32 build uses the same code.

## Consequences

No divider is needed, and the stock `controller` binary is unchanged (L-128). The hardware check proves that the
peripherals answer, not which board it is. A board that fails it restarts, three tries at a time, for ever.
[ADR 30](0030-remove-the-boot-time-hardware-check.md) removes the check and keeps the fixed config; the removal is #238, and
until it merges the check is still in the code.
