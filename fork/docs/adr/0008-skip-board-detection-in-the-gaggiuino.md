# 8. Skip board detection in the Gaggiuino V3 build

- **Status:** Accepted; amended by ADR 30 (the hardware check is to go in #238; still in the code until then)
- **Date:** 2026-12-05
- **Decided by:** Owner (chose), Assistant (did)
- **Was:** D-08 in the ledger (state: Implemented, builds)

## Decision

Board detection: skip it when built with `-DGAGGIUINO_V3` and use the fixed config, after a hardware check (L-129). First written for the ESP32 adapter; the STM32 build uses the same code.
