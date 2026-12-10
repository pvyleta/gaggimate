# 30. The boot-time hardware check goes

- **Status:** Accepted
- **Date:** 2026-12-10
- **Decided by:** Owner (#211)

## Context

ADR 8 replaced upstream's board-ID detection in the Gaggiuino V3 build with a fixed configuration and a hardware check at
boot (L-129): the MAX31855 must return well-formed frames and the ADC must answer, with a conversion time that tells an
ADS1015 from an ADS1115; otherwise the controller restarts, three tries at a time, for ever. It served the bring-up, and
R-02 (which ADC the board carries) closed on 2026-12-06 (L-155).

The hazard log (#211) found that the check adds no safety. A dead thermocouple amplifier makes every read fail, so the
sensor-error cut-off latches within about 3 s and the heater never comes on; a dead ADC is caught by the stale-pressure
stop (T-72). The check turns either into a restart loop instead.

## Decision

Remove the check: `GaggiuinoV3Check`, `BoardCheck.h` and their host test. The V3 build takes its fixed
configuration and logs it. Done with #231 on 2026-12-10, which closed #238. ADR 8 stands for the fixed configuration.

## Consequences

About 390 fewer lines in upstream's folders. A board with a dead amplifier starts and latches the sensor-error cut-off
instead of restarting. A board with a dead ADC still restarts for ever with its outputs off, now through the task
watchdog: `ADSAdc::setup()` returns before it creates its task, so the supervisor stops the controller about 2 s after
start-up (faults-and-watchdog.md 3.2). No safety stop changes.
