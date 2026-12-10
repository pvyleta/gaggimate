# 24. The standby timeout caps a steam rocker left on

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Owner (T-82, option (a))
- **Was:** D-T82-1 in the ledger (state: Decided)

## Decision

**The standby timeout stays the cap on a steam rocker left on; no code is added.** In GaggiMate the heater holds the steam
temperature for as long as the mode is Steam. The steam process ends after 10 minutes (`STEAM_SAFETY_DURATION_MS`), stops only
the pump and leaves the mode as it is; the module then goes to Standby once the standby timeout has passed (`Controller::loopLogic()`). At the
owner's 900 s (BENCH 2026-12-09) that is about 25 minutes after steam is ready, against Gaggiuino's 15, and the owner is
fine with it. A standby timeout of 0 removes the cap, and the web UI accepts 0, so keep it above 0
(fork/docs/GAGGIA-CLASSIC.md says so).
