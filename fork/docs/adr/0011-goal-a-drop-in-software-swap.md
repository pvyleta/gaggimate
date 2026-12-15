# 11. Goal: a drop-in software swap on unchanged hardware

- **Status:** Accepted; amended by [ADR 47](0047-a-wide-touch-display-replaces-the-module.md)
- **Date:** 2026-12-06
- **Decided by:** Owner (decided), Assistant (did the cleanup)
- **Was:** D-11 in the ledger

## Context

The first plan, of 2026-12-05, kept GaggiMate's controller on an ESP32. It replaced the BlackPill with an ESP32-S3
adapter in its socket (the RedPill, an ESP32-S3 board in the BlackPill's footprint, rather than a custom adapter), and
added a separate square touch display on J1. Porting the controller to the STM32 was rejected for now: upstream's code
depends on `esp_timer`, FreeRTOS, `Wire1.begin(sda, scl)`, NimBLE and ESP OTA. The adapter was not ordered, and the
owner was still weighing whether to stay on the BlackPill and Gaggiuino hardware instead. These decisions were D-02 to
D-05 and D-09; the [README](README.md) says where they went.

## Decision

**The goal is a drop-in software swap on unchanged hardware.** The official PCB v3, its BlackPill (from the official
Gaggiuino distribution) and the (unofficial) headless ESP32-S3 N16R8 module stay as they are, with no cable changes. The
controller runs on the BlackPill through the STM32 port, which reverses the earlier rejection of an STM32 port. The
display is the headless module. The ESP32 adapter and RedPill route and the touch display are shelved (issues labelled
`shelved`). Upstreaming is not planned.

## Consequences

The ESP32 adapter config and its two envs were removed from the branch on the same day and kept on the local branch
`shelved/redpill-adapter`. After that `-DGAGGIUINO_V3` means the STM32 build only. The adapter notes (`ADAPTER.md`) were
removed, and the STM32 notes (`STM32-SPIKE.md`) became `STM32-PORT.md`, now
[stm32-port.md](../architecture/stm32-port.md). No step may need a hardware or cable change: one is recorded as a
blocker instead (AGENTS.md, hard rule 2). The code is still brought up to upstream's bar without being sent upstream
([ADR 16](0016-the-fork-code-at-upstream-bar.md)).
