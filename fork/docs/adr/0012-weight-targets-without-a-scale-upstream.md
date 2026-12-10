# 12. Weight targets without a scale: upstream's virtual scale

- **Status:** Accepted
- **Date:** 2026-12-06
- **Decided by:** Owner (asked), Assistant (did, T-08)
- **Was:** D-12 in the ledger

## Context

A shot with a weight target needs a weight source: a Bluetooth scale paired with the display, or a hardware scale on the
controller. The owner's machine has neither. Upstream's nightly builds add a virtual scale, which counts the
controller's pump flow estimate as a weight source on boards that can dim the pump, and which the Gaggiuino board can.
It is gated by `-DNIGHTLY_BUILD`, which upstream sets only in its nightly CI and which gates nothing else in `src/` or
`lib/` (six blocks in `Controller.cpp` and `Controller.h`)
([gaggimate.md](../architecture/gaggimate.md#7-weight-targets-and-the-virtual-scale)).

## Decision

Enable upstream's virtual scale in `env:display-headless-n16r8` with `-DNIGHTLY_BUILD`, since that flag gates nothing
else here. After every update from upstream, re-check with `grep -rn NIGHTLY_BUILD src lib`.

## Consequences

The owner's machine can brew to a weight with no scale. How accurate the estimate is on that machine was untested when
this was decided, and is still UNVERIFIED.
