# 26. The heater-rise check is off and shelved

- **Status:** Superseded by [ADR 43](0043-the-heater-rise-check-is-on.md) (the check is on since 2026-12-12); amended by #312 (since 2026-12-12 the latch hold is built in every STM32 build, and
  `GM_HEATER_RISE_GUARD` builds only the check's off-state notice)
- **Date:** 2026-12-09
- **Decided by:** Owner
- **Was:** D-T95-1 in the ledger

## Context

T-77 (#169) added a check that stops a heater that runs hard while the boiler's reading does not rise
([faults-and-watchdog.md](../architecture/faults-and-watchdog.md#7-the-heater-rise-check-and-the-latch-hold)). Its
limits were never tuned on the machine (T-93), and no cold heat-up has been recorded. The one cold-start try, on
2026-12-09, began with the boiler at about 50 C (L-T94-1). The owner's words, 2026-12-09: turn T-77 off for now, keep it
behind a switch in the code (an `ifdef` or a feature flag), and shelve it. No further reason was given.

## Decision

**The heater-rise check of T-77 is switched off in every build and shelved.** `GM_HEATER_RISE_TRIP` turns the check on,
and no environment sets it (T-95). What stays on is the latch hold of `GM_HEATER_RISE_GUARD` (`GmControllerHooks::holdLatch()`): it
stops an output that a racing command switched back on after the over-temperature shutdown or the zero-cross fault
(T-71). It is not part of the rise check, and the owner did not ask for it to go.

## Consequences

**What this gives up:** R-T95-1. **To revive:** T-77 (#169). AGENTS.md hard rule 1 named the check as a cut-off that
agents must not weaken; it now says that the check is off by this decision. The alternatives that were weighed for the
check are in [faults-and-watchdog.md](../architecture/faults-and-watchdog.md#76-alternatives-weighed).
