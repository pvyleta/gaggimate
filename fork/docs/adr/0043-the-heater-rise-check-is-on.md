# 43. The heater-rise check is on, with a window from the autotune and its own error

- **Status:** Accepted; supersedes ADR 26; amended by [ADR 44](0044-machine-profiles-bring-a-heater-rise-window.md)
- **Date:** 2026-12-12
- **Decided by:** Owner, in the discussion of #352 (2026-12-12)

## Context

ADR 26 switched the heater-rise check (T-77, [#169](https://github.com/pvyleta/gaggimate/issues/169)) off on 2026-12-09
because its fixed limits (3 C within 30 s) were never tuned on the machine. With it off, a thermocouple that has come off
the boiler, or is shorted away from its tip, reads a valid low temperature, the PID holds the heater at full power, and
neither the 170 C cut-off nor the read-error count sees it (R-T95-1, hazard log H-02).

On 2026-12-12 the owner asked for the check back, but not with fixed limits, which suit one boiler only: GaggiMate runs on
machines from small single boilers to large ones. Its trip also showed the over-temperature's "Temperature error", so a
user could not tell a boiler that is too hot from one that does not heat. A first version with the fixed limits (#351,
pull request #353) was closed unmerged.

## Decision

1. **The check is on.** `controller-stm32-blackpill` and its slot and faulttest builds set `GM_HEATER_RISE_TRIP` next to
   `GM_HEATER_RISE_GUARD`.
2. **The window comes from the boiler's step response.** The PID autotune already measures it: the dead time, the lag and
   the steepest rise at full power. The controller now sends them with the autotune result; the module keeps them
   (setting `boilerStep`) and sends them with the heater gains. The window is the dead time plus three times the time 3 C
   takes at that rise, at least 1.3 times the dead time plus twice the lag, and never below 10 s or above 45 s. Without a
   step response (no autotune since this change, or a broken one) it is 45 s. On this machine (9 s, 4.6 s, 1.48 C/s) it
   is 20.9 s.
3. **It arms at 80 % output** (was 90 %), **with the pump off** (the brew valve no longer counts: without the pump no water
   flows), **below 95 C** (unchanged: above it, steam through the manual knob cools the boiler unseen).
4. **A trip has its own error, 65** (`ERROR_CODE_HEATER_RISE`): every output off, latched until a restart like errors 4
   and 64, and the module shows "Boiler not heating, check thermocouple".

The display changes (keeping and sending the step response, the message) are generic in the sense of ADR 35. The new
protocol fields are optional proto3 fields, so either end talks to an older one; an older controller sends no step
response, and an older module sends none, which leaves the 45 s default.

## Consequences

- R-T95-1 is closed for builds from this one on.
- The stock `controller` binary changes: the protocol fields and the autotune callback live in upstream's shared code.
- The limits got no tuning run of their own on the machine. The owner closed that on 2026-12-24 (T-93,
  [#431](https://github.com/pvyleta/gaggimate/issues/431)): daily use with the check on since 2026-12-13 stands in for it
  (the date is UNVERIFIED: from the install's report, with no log line kept;
  [lab notebook, 2026-12-24](../lab-notebook/2026-12-24.md)). The window in force there is 19.9 s, and the logged
  heat-ups left about 8 s of it (BENCH, [lab notebook, 2026-12-25](../lab-notebook/2026-12-25.md)). The slow version of
  the host test's model needs up to 20.5 s, so a boiler that slow would trip falsely with it; a false trip stops the
  heater until a restart and names itself in the log (`Heater runaway: output ...`).
- The owner has to run the autotune once after installing it, or the 45 s default applies.
- Installing a build with this change needed the owner's yes until
  [ADR 57](0057-agents-install-firmware-without-asking.md).

## Amendment, 2026-12-24: 45 s during an autotune

- **Status:** Accepted
- **Decided by:** Owner, 2026-12-25, when asked whether to merge this change
  ([#429](https://github.com/pvyleta/gaggimate/issues/429)). The decision covers the merge; installing a build with it
  was a separate question until ADR 57.

While the heater autotunes, the check uses the 45 s window in place of the stored one. An autotune on a boiler that is
still heating stores a window of about 10 s. Every cold heat-up then trips error 65, and so would the power step of the
autotune that could replace it. The check can trip later than before only during an autotune, and never later than without a
step response. The window's formula and limits, the 80 % and the 95 C stay.

So that such a window is not stored in the first place, the module sends an autotune only once heater and pump have been
off for 60 s ([faults-and-watchdog.md](../architecture/faults-and-watchdog.md#75-the-rule-and-its-numbers) section 7.5).
