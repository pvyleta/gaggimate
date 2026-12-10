# 31. Pressure at idle is left as it is

- **Status:** Accepted
- **Date:** 2026-12-10
- **Decided by:** Owner (#172)

## Decision

**The firmware does not release the pressure at idle, and the boiler fill stays as it is.** With the valve shut the
pressure rises as the boiler heats and falls as it cools: 11.6 bar in a heat-up and 12 bar, the top of the sensor's range,
after a shot (BENCH 2026-12-10, [lab notebook](../lab-notebook/2026-12-10.md)). The owner's words, 2026-12-10: "i know the
behavior you describe is correct, pressure builds up and then falls when temperature drops". Gaggiuino opened the valve at
idle to release it; GaggiMate does not (T-81). The pressure after steaming was not measured. The risk is H-10 in the
[hazard log](../safety/hazard-log.md#h-10-pressure-or-hot-water-where-nobody-expects-it-at-idle).
