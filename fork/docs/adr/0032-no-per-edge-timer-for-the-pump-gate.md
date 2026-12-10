# 32. No per-edge hardware timer for the pump's gate

- **Status:** Rejected
- **Date:** 2026-12-09
- **Decided by:** Assistant (T-71), preferring what changes the normal pump drive least

## Context

GaggiMate's PSM library writes the pump's gate (PA1) only in the zero-cross interrupt. If the edges stop while the gate
is high and mains still reaches the triac, no ordinary stop lowers the pin, and the pump runs at full power. Gaggiuino's
PSM did not have this gap: it restarted a hardware timer at every edge and forced the gate low when the timer ran out,
6 ms after the edge at 50 Hz and 5 ms at 60 Hz. The swap to GaggiMate lost that (L-196). T-71 (#163) had to bound the time
the gate can stay high with no edges to tens of milliseconds. Three options were weighed
([faults-and-watchdog.md](../architecture/faults-and-watchdog.md#62-options-weighed)):

- **(a) Gaggiuino's timer:** end every gate pulse 5 or 6 ms after its edge. The bound is 6 ms, but the normal drive
  changes: the gate would be 6 ms pulses where it is now held for the whole cycle. It ran on this board under Gaggiuino,
  but it needs a fork of PSM, or a timer outside PSM that races its writes. Before the pulse is shortened, the triac's
  latching margin with the pump's inductive, half-wave load would have to be worked out.
- **(b) A zero-cross watchdog:** a missing-pulse detector that cuts the gate and raises a fault when no edge came for 25 ms.
  The bound is 27 ms, the normal drive is unchanged, and PSM needs no change.
- **(c) Both:** (a)'s change, for about 20 ms less, which is about one stroke of the pump.

## Decision

Not done: options (a) and (c). The per-edge hardware timer is not used, whether alone or with the watchdog. It changes
the drive that the owner uses every day, needs a fork of PSM, and its latching margin is unknown, for about one pump
stroke less than (b).

## Consequences

Option (b) was built instead (T-71, L-196). It bounds an uncontrolled gate to 27 ms, at most two strokes of the
vibratory pump, where there was no bound before, and it shortens no pulse. How it works, and what it does after a fault,
is in [faults-and-watchdog.md](../architecture/faults-and-watchdog.md#6-the-zero-cross-watchdog-of-the-pumps-gate).
Option (a) would need the latching margin worked out first.
