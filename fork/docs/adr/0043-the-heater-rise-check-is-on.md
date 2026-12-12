# 43. The heater-rise check is on

- **Status:** Accepted; supersedes ADR 26
- **Date:** 2026-12-12
- **Decided by:** Owner ("enable it in the sw", #351)

## Context

ADR 26 switched the heater-rise check (T-77, [#169](https://github.com/pvyleta/gaggimate/issues/169)) off on 2026-12-09
because its limits were never tuned on the machine. With it off, a thermocouple that has come off the boiler, or is
shorted away from its tip, reads a valid low temperature, the PID holds the heater at full power, and neither the 170 C
cut-off nor the read-error count sees it (R-T95-1, hazard log H-02). Only the boiler's thermal fuse stops that heater.
On 2026-12-12, after a reminder of the check's limits, the owner asked for it to be turned on (#351).

## Decision

**`controller-stm32-blackpill` sets `GM_HEATER_RISE_TRIP` next to `GM_HEATER_RISE_GUARD`.** The check runs with the
limits of T-77 unchanged: the heater on at 90 % output or more, no water drawn, a reading between 0 and 95 C; a trip
when the reading has not risen 3 C above the window's lowest reading within 30 s. A trip ends in the over-temperature's
own shutdown (error 4, latched until a restart). Removing either flag again needs the owner.

## Consequences

- R-T95-1 is closed for every build from this one on; a build from T-95 up to this one still has the check off.
- The limits are still untuned (T-93, [#184](https://github.com/pvyleta/gaggimate/issues/184)). A false trip stops the
  heater until a restart; the log line `Heater runaway: output ...` names it. The first cold heat-up and steam session
  on the machine with this build are the check's test there.
- A trip shows the same "Temperature error" as an over-temperature until it gets its own code
  ([#352](https://github.com/pvyleta/gaggimate/issues/352)).
- Installing a build with this change needs the owner's yes and the set-up of the mains rules (AGENTS.md hard rule 5).
