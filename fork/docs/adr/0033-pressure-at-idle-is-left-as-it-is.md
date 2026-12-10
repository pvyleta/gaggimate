# 33. Pressure at idle is left as it is

- **Status:** Accepted
- **Date:** 2026-12-10
- **Decided by:** Owner (#172)

## Context

Gaggiuino opened the valve at idle to release the pressure; GaggiMate does not (T-81). With the valve shut the pressure
rises as the boiler heats and falls as it cools: 11.6 bar in a heat-up and 12 bar, the top of the sensor's range, after a
shot (BENCH 2026-12-10, [lab notebook](../lab-notebook/2026-12-10.md)). The pressure after steaming was not measured. The
owner's words, 2026-12-10: "i know the behavior you describe is correct, pressure builds up and then falls when
temperature drops".

## Decision

**The firmware does not release the pressure at idle, and the boiler fill stays as it is.**

## Consequences

The pressure stays in the boiler until it cools or the steam knob is opened (that a stock Classic does the same is
UNVERIFIED). A reading of 12 bar is the sensor's ceiling, so the true peak is not known. The risk, and what is not known
about it, is H-10 in the
[hazard log](../safety/hazard-log.md#h-10-pressure-or-hot-water-where-nobody-expects-it-at-idle).
