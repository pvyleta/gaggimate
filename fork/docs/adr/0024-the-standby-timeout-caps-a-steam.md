# 24. The standby timeout caps a steam rocker left on

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Owner (T-82, option (a))
- **Was:** D-T82-1 in the ledger

## Context

Gaggiuino cut the heater when steam was forgotten: after 15 minutes at steam pressure it held the heater, pump and steam
relays off, with the popup "TURN STEAM OFF NOW!", until the steam switch was off. In GaggiMate the heater holds the
steam temperature for as long as the mode is Steam. The steam process ends after 10 minutes
(`STEAM_SAFETY_DURATION_MS`), stops only the pump and leaves the mode as it is. The module then goes to Standby once the
standby timeout has passed (`Controller::loopLogic()`). At the owner's 900 s (BENCH 2026-12-09) that is about 25 minutes
after steam is ready, against Gaggiuino's 15. A standby timeout of 0 removes the cap, and the web UI accepts 0.

Three options were put to the owner (T-82): (a) keep the standby timeout as the cap and write down that 0 removes it,
with no code; (b) leave Steam mode for Standby when the steam process ends, so that the cap is 10 minutes whatever the
standby setting says, behind a `GM_*` flag in the module (the assistant's recommendation, since the code already knows
the moment and the change only ever ends heating sooner); (c) a limit in the controller, which would cover a hung module
but is a safety path, while a dead module is already covered by the 20 s stop.

## Decision

**The standby timeout stays the cap on a steam rocker left on; no code is added.** The owner is fine with about 25
minutes.

## Consequences

The cap rests on a setting that the web UI can change, so the standby timeout must stay above 0
([gaggia-classic.md](../hardware/gaggia-classic.md#4-standby) says so). Option (b) was not built.
