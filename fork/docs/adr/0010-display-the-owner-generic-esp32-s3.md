# 10. Display: the owner's generic ESP32-S3 N16R8 module

- **Status:** Accepted
- **Date:** 2026-12-05
- **Decided by:** Owner (asked), Assistant (did)
- **Was:** D-10 in the ledger (state: Implemented, builds (L-135). Not run on hardware.)

## Decision

Display: the owner's generic ESP32-S3-WROOM-1 N16R8 module, already wired for Gaggiuino headless. Reuse that wiring: `env:display-headless-n16r8` sets the UART to GPIO17 (TX) and GPIO18 (RX) and the SD pins to 10 to 13, and `HeadlessDriver.h` reads them from `GM_HEADLESS_*_PIN` flags whose defaults leave the stock envs unchanged.
