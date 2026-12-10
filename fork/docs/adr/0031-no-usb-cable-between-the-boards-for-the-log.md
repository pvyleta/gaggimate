# 31. No USB cable between the boards for the controller's log

- **Status:** Rejected
- **Date:** 2026-12-07
- **Decided by:** Owner (asked), Assistant (weighed it, SQ-03 #88)

## Context

On 2026-12-07 the owner asked for every check that needs a USB cable at the machine to be done wirelessly. The
controller's log and its serial commands existed only on the BlackPill's USB-C port. The owner asked whether a USB cable
from that port to the module's second port, the ESP32-S3's own USB, would do it.

## Decision

Not done: a USB cable between the BlackPill and the module to carry the controller's log and commands. It was rejected
before anything was built, for three reasons (DERIVED, except where marked):

- The ESP32-S3 would have to be a USB host to read the BlackPill's USB log. Arduino-ESP32 has no ready serial class for
  that, so the ESP-IDF `usb_host` and its CDC-ACM host driver would be needed.
- Both boards are powered from the Gaggiuino PCB, and the cable would join their 5 V lines.
- It would still not flash the BlackPill, because the STM32's ROM USB bootloader starts only with BOOT0 held at reset
  (VERIFIED, from the docs).

## Consequences

The log travels over J1 instead, on a channel of its own (`UartTransport::CHANNEL_LOG`, channel 2), behind
`-DGM_REMOTE_LOG`. The module keeps the last 32 KB and serves it over Wi-Fi, and passes console characters back to the
controller. Nothing is rewired, and both boards are flashed once the usual way. The log has been read over Wi-Fi on the
owner's machine since 2026-12-07 (BENCH, L-167). The design is in [remote-log.md](../architecture/remote-log.md).
