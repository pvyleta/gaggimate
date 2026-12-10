# 26. The heater-rise check is off and shelved

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Owner
- **Was:** D-T95-1 in the ledger (state: Decided)

## Decision

**The heater-rise check of T-77 is switched off in every build and shelved.** The owner's words, 2026-12-09: turn T-77 off
for now, keep it behind a switch in the code (an `ifdef` or a feature flag), and shelve it. No further reason was given.
What the record shows: the limits were never tuned on the machine (T-93), no cold heat-up has been recorded, and the one
cold-start try on 2026-12-09 began with the boiler at about 50 C (L-T94-1).

`GM_HEATER_RISE_TRIP` turns the check on, and no environment sets it (T-95). What stays on is the latch hold of
`GM_HEATER_RISE_GUARD` (`holdRunawayLatch()`): it stops an output that a racing command switched back on after the
over-temperature shutdown or the zero-cross fault (T-71), so it is not part of the rise check and the owner did not ask for
it to go. **What this gives up:** R-T95-1. **To revive:** T-77 (#169). AGENTS.md hard rule 1 named the check as a
cut-off that agents must not weaken; it now says the check is off by this decision.
