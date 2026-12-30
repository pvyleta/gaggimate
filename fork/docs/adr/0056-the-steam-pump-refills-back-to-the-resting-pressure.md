# 56. In Steam the pump starts when the pressure falls, and refills back to the pressure from before

- **Status:** Accepted. Host-tested and sim-tested; not yet tried on the machine, and its numbers are provisional (#86).
- **Date:** 2026-12-30
- **Decided by:** Owner: "once pressure starts dropping we need to refill back to same pressure. There is no other way
  than that the water left through the wand" (2026-12-30, #86). The numbers, and what counts as the pressure from before
  on a boiler full of water, are the agent's.

## Context

[ADR 55](0055-the-steam-pump-starts-when-the-pressure-drops.md) raised the steam pump's pressure limit from the fixed
Steam Pump Cutoff (2 bar) to the saturation pressure a margin below the shown boiler temperature. The margin was the
Temperature Offset plus 2 C, which on the owner's machine (offset 6 C, steam at 155 C) starts the pump at about 3.3 bar.

On 2026-12-30 the owner steamed milk on a build with the fixed 2 bar: the pressure fell to about 3.3 bar and stayed
there, and nothing was refilled (BENCH, the owner's report; no recording). So a wand in use holds the boiler
near 3.3 bar, the limit of ADR 55 sits where the pressure settles, and its pump would hardly run. A logged steaming
shows why a limit taken from the temperature has little room: the shown temperature falls with the pressure, from 154 C
to 148 C in about 30 s with the wand open (BENCH 2026-12-24 14:50), and the saturation pressure at 148 C is 3.5 bar.

The owner wants the refill to start as soon as the pressure starts to fall. With the wand shut a boiler at steam
temperature holds its pressure, so a pressure that falls means that steam has left, and water with it.

With the wand shut after a shot the boiler is full of water and reads 11.4 to 11.6 bar (BENCH 2026-12-10, 2026-12-11).
That is the pump's pressure held in, not steam, and it is gone as soon as the wand lets a little water out.

## Decision

In the module (`fork/display/SteamRefill.h`, `GM_STEAM_REFILL`), replacing the rule of ADR 55:

1. **The module follows the pressure the boiler holds at rest** while the steam pump is armed: a rising reading at once,
   a falling one by at most 0.02 bar a second, so that a boiler which settles after heating up moves the resting pressure
   and starts nothing.
2. **A fall of 0.3 bar below the resting pressure starts the pump**: the pump's limit goes from the Steam Pump Cutoff to
   the resting pressure. The flow is the setting's (0.4 ml/s by default), and the controller still takes the lower of the
   duty for the flow and the duty that holds the limit.
3. **The pump runs until the pressure is back**: within 0.05 bar of the resting pressure the limit is the Steam Pump
   Cutoff again. While the pump runs the resting pressure stays as it was.
4. **The resting pressure counts for no more than the saturation pressure at the steam target**, and that for no more
   than 5.1 bar. A boiler full of water therefore counts as holding its steam pressure: at a target of 155 C the pump
   starts at 4.1 bar and stops at 4.4 bar.
5. **Nothing else changes.** Below the Steam Pump Cutoff the pump runs as before, and a cutoff of 0 stays "no limit". The
   steam assist still starts within 5 C of the steam target and ends after 10 minutes. The Temperature Offset no longer
   takes part.

The 0.3 bar and the 0.02 bar a second are provisional until a steaming with pressure is recorded on the machine.

## Alternatives

- **A smaller margin in ADR 55's rule.** The shown temperature falls during a steaming, and the limit with it; the room
  between the limit and the pressure of a wand in use is 0.1 to 0.2 bar at best.
- **A higher fixed cutoff.** A setting, no firmware. One value has to fit every steam temperature, and above the boiler's
  resting pressure it runs the pump with the wand shut.
- **The limit at the saturation pressure of the steam target, without following the reading.** The same as this rule on
  a boiler that rests at or above that pressure. A boiler that rests below it, because its water is cooler than the
  reading says, would get water with the wand shut until it is full.
- **Refill a boiler full of water back to its 11.5 bar.** That is the owner's rule taken by the letter. It asks the pump
  for brew pressure on a boiler at steam temperature for a few millilitres of water, and the reading says nothing about
  steam there.
- **Flow that follows the heater's duty**, and **the energy budget of the first #86**: as in ADR 55.

## Consequences

- With the wand open the pump runs for the whole steaming, at the flow of the setting. 0.4 ml/s is about what the heater
  can turn to steam (DERIVED: 0.4 g/s from 20 C to steam at 146 C takes about 1.1 kW).
- After the wand is shut the pump runs on until the pressure is back. If the heater gets there first, the boiler keeps a
  space for steam. If not, the boiler ends full of water, the pressure passes the resting value at once and the pump
  stops; the next steaming then starts with water from the wand, as it does after every shot.
- A start by mistake (a fast fall that was no wand) ends the same way: at the resting pressure or with a full boiler.
- A wand opened so gently that the pressure falls by less than 0.02 bar a second starts nothing until the reading is
  under the Steam Pump Cutoff.
- The status's target pressure in Steam is the Steam Pump Cutoff at rest and the resting pressure while the pump refills.
- The boiler cut-offs, the 10-minute steam limit and the link-loss stop are untouched. The change is in the module only;
  it changes when the pump runs, so its install waited for the owner (ADR 23) until
  [ADR 57](0057-agents-install-firmware-without-asking.md).
