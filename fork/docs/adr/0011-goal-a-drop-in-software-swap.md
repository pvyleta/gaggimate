# 11. Goal: a drop-in software swap on unchanged hardware

- **Status:** Accepted
- **Date:** 2026-12-06
- **Decided by:** Owner (decided), Assistant (did the cleanup)
- **Was:** D-11 in the ledger (state: Decided)

## Decision

**Goal: a drop-in software swap on unchanged hardware.** The official PCB v3, its BlackPill (from the official Gaggiuino distribution) and the (unofficial) headless ESP32-S3 N16R8 module stay as they are, with no cable changes. The controller runs on the BlackPill through the STM32 port (reverses the earlier rejection of an STM32 port, old D-04); the display is the headless module. The ESP32 adapter and RedPill route and the touch display are shelved (issues labelled `shelved`). Upstreaming is not planned. Done the same day: the ESP32 adapter config and its two envs removed from this branch (kept on `shelved/redpill-adapter`), `ADAPTER.md` removed, `STM32-SPIKE.md` renamed to `STM32-PORT.md`, the STM32 env set to upload over DFU.
