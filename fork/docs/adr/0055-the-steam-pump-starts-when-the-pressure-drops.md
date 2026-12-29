# 55. In Steam the pump starts when the pressure drops below what the closed boiler holds

- **Status:** Accepted. Host-tested and sim-tested; not yet tried on the machine, and the margin is provisional (#86).
- **Date:** 2026-12-30
- **Decided by:** Owner: the pump refills as soon as steam leaving through the wand lowers the pressure, as the current
  Gaggiuino firmware does (2026-12-30, #86). The rule and its numbers are the agent's.

## Context

Steam that leaves through the wand takes water out of the boiler. Upstream puts water back in Steam with a small pump
flow (Steam Pump Percentage, 0.4 ml/s by default) while the pressure reads under a fixed limit (Steam Pump Cutoff, 2 bar by
default). Gaggiuino's legacy firmware has the same rule (`gg-legacy`, `just_do_coffee.cpp`). A wand opened only partly
leaves the boiler above 2 bar, and then nothing is put back. Three steamings logged on the owner's machine (2026-12-24 and
2026-12-25) show no pump activity in Steam; they hold no pressure, so that the reading stayed above 2 bar is UNVERIFIED.

How the current Gaggiuino firmware decides is not known: its source is not public (L-043).

An earlier plan (SQ-01, the first text of #86) estimated the water lost from the heater's energy and refilled to match. It
was dropped on 2026-12-29: the loss is the difference of two nearly equal figures, each known less well than the
difference, and with the wand shut after a shot the boiler is full of water and reads 11.4 to 11.6 bar (BENCH 2026-12-10,
2026-12-11), so the pressure gives no water temperature there.

## Decision

In the module (`fork/display/SteamRefill.h`, `GM_STEAM_REFILL`), the pressure limit of the steam pump follows the boiler:

1. **The limit is the saturation pressure 10 C below the shown boiler temperature**, and never less than the Steam Pump
   Cutoff setting. A closed boiler that holds steam sits at the saturation pressure of its water, and steam leaving takes
   the pressure below that at once. At 155 C the limit is 3.1 bar in place of 2.
2. **The margin of 10 C** keeps the pump off with the wand shut, where the water is cooler than the reading. It is
   provisional until a steaming with pressure is recorded on the machine.
3. **Nothing else changes.** The flow is the setting's. The controller still takes the lower of the duty for the flow and
   the duty that holds the limit, so the pump fades out at the limit. A cutoff of 0 stays "no limit". The limit never
   exceeds 5.1 bar, the saturation pressure at 160 C. The steam assist still starts within 5 C of the steam target and
   ends after 10 minutes.

## Alternatives

- **A higher fixed cutoff.** A setting, no firmware. It does not follow the boiler when the reading falls during a long
  steaming, and one value has to fit every steam temperature.
- **Flow that follows the heater's duty.** Puts back what the heater can turn to steam. It answers the heater, which lags
  the wand by seconds, and feeds water while the boiler only reheats.
- **Start on the pressure's rate of fall.** Needs a filtered derivative of a noisy reading and a second rule for when to
  stop.

## Consequences

- A margin too small feeds a closed boiler until it is full of water. The pressure then climbs to the limit and the
  controller stops the pump, as at the setting today. The next steaming starts with water from the wand.
- The status's target pressure in Steam is the limit, so it moves with the boiler temperature.
- The boiler cut-offs, the 10-minute steam limit and the link-loss stop are untouched. The change is in the module only;
  it changes when the pump runs, so its install waits for the owner (ADR 23).
