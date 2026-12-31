# 58. While the wand is open the steam pump puts back what leaves

- **Status:** Accepted; supersedes [ADR 56](0056-the-steam-pump-refills-back-to-the-resting-pressure.md). Tried on
  the machine on 2026-12-30, and again on 2026-12-31 with points 4 and 6 as they are here: it ran from the opening of the
  knob to the shutting and put back 16 ml where the jug gained 22.7 g.
- **Date:** 2026-12-30
- **Decided by:** Owner: the pump should start earlier and run for the whole steaming, and its flow should be calculated from
  the rate of the pressure drop instead of being fixed (2026-12-30, #86). How the knob is read and the rate worked out, and
  all numbers, are the agent's.

## Context

ADR 56 ran the pump at 0.4 ml/s from 0.3 bar below the resting pressure until the pressure was back. Two steamings were
recorded with one frame a second (BENCH 2026-12-30, #86, steam target 155 C):

| | 11:45, rule before ADR 56 | 15:17, ADR 56 |
|---|---|---|
| Knob | far open, 58 s | barely open, 76 s |
| Pressure at the opening, one second later | 8.9, 7.4 bar | 9.5, 8.5 bar |
| Pressure with the steam flowing | 1.9 bar | 3.9 to 4.9 bar |
| At the shutting, one second later | 1.9, 3.6 bar | 4.9, 5.8 bar |
| Water put back | 8.5 ml | 8.4 ml, from 19 s after the opening for 22 s |
| Steam | about 22 g by the heat balance | 21 g in the jug |

- The pressure before the opening is far above the steam's own, so a limit at the steam pressure starts the pump late.
- With the knob barely open the heater brings the pressure back by itself, and the pump stopped with steam still leaving.
- Both turns of the knob step the pressure by 0.8 to 1.6 bar within a second. With the knob untouched, the most was 0.5 bar in
  two seconds.
- The heater got no power for up to a minute at a time while it was asked for 45 to 80 % (#649). During such a spell the
  heat balance reads three times the steam.
- Steam divided by the absolute pressure stayed the same through each steaming: about 0.14 and 0.04 g/s per bar (DERIVED).

## Decision

In the module (`fork/display/SteamRefill.h`, `GM_STEAM_REFILL`), while the steam pump is armed:

1. **A fall of 0.6 bar within 2 s opens, a climb of 0.6 bar within 2 s shuts.** For a knob turned gently, a pressure 0.3 bar
   below what the boiler held (at most the steam pressure at the target) opens too, and 5 s with less than 0.05 g/s of
   steam in the heat balance shut.
2. **While open, the pump's flow is the steam's rate**: the heater's 1300 W times its duty, less 0.2 kW to the room, less
   what warms the fresh water, less what warms the boiler (0.94 kJ/C, from the slope of the steam's temperature over 5 s,
   which the pressure gives), divided by the heat of evaporation.
3. **Heat that does not arrive is left out.** With the knob shut, a boiler that warms by 0.3 kW less than it was asked to
   marks the heater as missing. The mark goes when a balance without the heater would need less than no steam.
4. **The steam per bar of absolute pressure follows its estimate slowly**: down with a time constant of 3 s, up by at most
   0.006 g/s per bar each second, until the knob is opened further. A heater that drops out during a steaming therefore raises
   the flow only slowly. A jump of the pressure with the knob open, as the third recording has (0.45 bar for 2 s,
   BENCH 2026-12-30), chokes the flow only for a moment; the first version fell at once, rose by 2 % a second and put back
   11 ml where this one puts back 18 (host test).
5. **The flow stays between a quarter and twice the Steam Pump Assist setting** (0.1 to 0.8 ml/s). Above the steam
   pressure at the target it stays at the setting at most: the boiler is still full there, and what is pumped in pushes
   water out of the wand. For the first 2.5 s after each opening there is no slope yet, and the flow is the most that this
   point allows. When the heater turns out to be back, the flow goes to the full balance at once.
6. **The pump's limit starts 1.5 bar above the pressure after the opening, at most at the pressure held before it.** It
   follows the pressure down, and not up. It is never less than 1.5 bar above the steam pressure at the target, so a boiler
   that rested below that has a limit above its resting pressure.
7. **Shut, everything is as upstream:** the pump runs below the Steam Pump Cutoff at the setting's flow. A cutoff of 0 stays
   "no limit", an assist of 0 stays off.

Played back through this rule, the two recordings above get 25 and 18 ml, and the third, made with the first version
of it, 18 ml for a jug that gained 27 g, about half of it water from the full boiler (host test). The pressure in them is
that of the rule before, so this checks the knob and the size of the flow, not how the boiler answers.

On the machine with this rule (BENCH 2026-12-31 15:51, steam target 150 C, read from the display's log):

| | |
|---|---|
| Knob | open 2 s to let the first water out, shut 9 s, then open 48 s |
| Pump | on within a second of each opening, off within a second of each shutting; 0.25 to 0.42 ml/s in the 48 s |
| Put back | 0.3 ml in the 2 s, 16.0 ml in the 48 s |
| Jug, over the 48 s | 22.7 g, of which about 9 g steam; the rest is water from the full boiler, mostly in the first 12 s (DERIVED) |
| Pressure | 10.7 bar before the opening, 5.3 bar after 12 s, 3.35 bar at the end |

The 9 g are the balance of point 2 worked out afterwards with the shown temperature, which stayed at 150 C for the first 12 s.
The rule takes the temperature from the pressure instead. While a full boiler lets out its water, the pressure falls far from
above the steam's own, and the rule reads that as heat given off: 20 g over the 48 s (DERIVED). Point 5's bound above the
steam pressure is what kept it at 16 ml. In the last 36 s the two balances agree, at 9 g for 11.5 ml put back.

## Alternatives

- **The setting's flow for as long as the knob is open.** Simple, and right within a factor of two in both recordings: it
  puts back too little with the knob far open and too much with it barely open. The owner asked for the calculated rate.
- **The rate from the pressure drop alone.** Once the heater keeps up the pressure stands still while steam leaves.
- **The heat balance without points 3 and 4.** About 27 ml for the 21 g of the second steaming, most of it too much in the
  first 25 s.
- **Hold the pressure with the pump.** Cold water does not raise the pressure of a boiler with steam in it.

## Consequences

- The numbers in point 2 are the owner's boiler. Another heater or boiler gets a wrong rate, within the bounds of point 5.
- If a shutting is missed, the boiler fills until the pressure steps up or reaches the limit: about 6 bar, or in the first
  seconds the pressure held before the opening if that is higher.
- The status's target pressure and target flow in Steam show the pump's limit and the calculated flow.
- The boiler cut-offs, the 10-minute steam limit and the link-loss stop are untouched. The change is in the module only.
