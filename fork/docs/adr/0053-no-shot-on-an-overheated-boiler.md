# 53. No shot on an overheated boiler, and cooling goes through the steam wand

- **Status:** Accepted. The block, the question and a first cooling ran on the machine on 2026-12-25 (#488), the gentler
  cooling of point 3 on 2026-12-26 (#499).
- **Date:** 2026-12-24
- **Decided by:** Owner: the block above 98 C, the question off the target, the option to cool, and the higher limit for a
  hot profile (2026-12-24, #470); less water near the target, and less pressure (2026-12-25, #499). The way out of the
  water and the cooling's limits are the agent's.

## Context

After steaming on 2026-12-24 the owner's boiler came back to Brew at 157 C and took about 17 minutes to reach 93 C (BENCH,
#380). Nothing held a shot in that time, as in the stock firmware. Above 100 C the water of a shot turns partly to steam
as it leaves the group head, where a portafilter and hands are.

## Decision

All of it is in the module (`fork/display/BrewGuard.h`, `GM_BREW_GUARD`); temperatures are the shown ones.

1. **No shot starts above 98 C**, or above the profile's target plus 2 C where that is higher (from 96 C up), since a
   hotter profile could otherwise never brew. It holds for every way to start one, and an answer to a question does not
   pass it. A profile counts as a shot when a phase opens the brew valve, so the pump tools' runs through the steam wand
   go on. Flush, steam and hot water stay allowed, as before.
2. **More than 2 C off the target, a shot asks first**, hot or cold. The question is upstream's confirmation for
   error-level warnings, so there is one question whatever the reasons. The next press of the brew switch within a minute,
   with the same profile, answers it: a module without a screen had no way to answer at the switch. The level Ignore for
   "Temperature not stable" turns the question off, not the block.
3. **A person can cool the boiler.** Cold tank water goes through it and out of the steam wand at 1 bar, brew valve
   shut and heater off, as the web UI's calibration tool does. It starts only from a button, after a text that says
   where the steam comes out, and stops when the forecast (below) reaches the target, by hand, on a mode change, after
   180 s, when the reading has not fallen by 3 C in 40 s (the steam valve shut, or the tank empty; after a
   first fall and where a shot may start, that counts as cooled), or when a tank sensor reads low. The module ends it, so a closed
   page does not leave it running. Over the last 12 C the flow falls in step with the distance, to 2 ml/s: the reading
   trails the boiler by about 10 s. The first cooling, at 2 bar and full flow to the end, went from 106 C to the target
   in 27 s with 190 ml, and then on to 84.7 C (BENCH 2026-12-25, #488). The gentler one, at 3 ml/s in the end (BENCH
   2026-12-26, #499), went from 101 C to the target in 22 s with 71 ml, and on to 88.8 C; from 144 C it reached 94 C in
   its 90 s with 163 ml, half of that time steam alone, and went on to 88.8 C too. The limit was 90 s until a cooling
   from 154 C ended at 112 C (BENCH 2026-12-28, #499): the pump waits until the boiler is below 1 bar, and only steam
   left for the first 70 s. The owner asked for more; the model needs about 130 s and half a litre from 155 C
   (DERIVED). At 2 ml/s the model ends about 1 C higher (DERIVED, #524).

   So the water stops before the reading is at the target. **The forecast:** without water the reading falls on by its
   slope over the last 3 s times 8 s, at most 5 C. In the three logged coolings it was 6 to 9 s (BENCH, #499). In a heat
   balance fitted to them, a cooling from 106 C takes 71 to 79 ml and goes to about 92 C, instead of 90 to 98 ml and 89 to
   90 C (DERIVED). The balance: boiler, water and the group's share take about 2.1 kJ/K, about 7 ml of tank water per
   degree. It is not used as a fixed amount of water: the slope already counts the heat that leaves as steam. The limit of
   5 C, less for a target above 93 C, keeps the end where cooling is no longer offered. On the machine (BENCH 2026-12-28, #499) a cooling from
   114 C stopped at about 97 C after 39 s and 130 ml, and the reading went on to 90.6 C for a target of 93 C; one from
   99.4 C stopped after 20 s and 56 ml and went on to 92.9 C.

   With the valve open and before the first water, the pressure gives the boiler's own temperature through the steam
   table: from 136 to 120 C it matched the reading of 8 s later within 2 C (BENCH 2026-12-26, #499), which supports the
   8 s. Once the pump runs, the pressure is the pump's.

   The 40 s leave time to open the valve and for the slow fall near the target; at 2 C in 20 s a cooling that worked was
   ended. With the valve shut, a boiler above about 105 C falls fast enough by itself, so there the 180 s limit ends it.

   The pump is rated for 2 minutes on, 1 minute off. In place of a pause, cooling runs it at 60 % power at most, by a flow
   limit from the pump's calibration (the owner, 2026-12-31, #675; `fork/display/PumpDuty.h`).

   **Below 50 C** (the owner, 2026-12-31, #689), for a PID autotune: the web UI's Calibration page starts the same run with
   a fixed end at 48 C, full flow to the end and no forecast. The module selects Standby after it, however it ends,
   unless a person has picked another mode: Brew would heat the boiler again. The page used to do all of that itself, so with the page closed nothing but the time limit
   ended the run. A fall of less than 3 C in 40 s ends it here too, as not cooled: from 91 C the reading reached 48 C
   after 135 s, falling by about 9 C over its last 40 s, and went on to 42.7 C (BENCH 2026-12-31, #689).
4. **The boost warm-up (ADR 50) keeps its own hold.** While it boosts or coasts, cooling is not offered: the group needs
   that heat.

## Alternatives

- **Cooling through the group head**, as a cooling flush does. It needs no valve opened by hand, but the first water out
  is steam where hands and a portafilter are. Rejected; a flush stays possible for who wants it.
- **Full flow, stopped early on a predicted temperature.** It stakes the end on one measured delay. The owner chose less
  water near the target; the forecast came on top of that once three coolings were logged (2026-12-26).
- **Cooling by itself after steam.** Rejected: nothing may push steam out with nobody there.
- **A block at 98 C for every profile.** The owner chose the higher limit for hot profiles.

## Consequences

- No controller stop changes, and the controller is unchanged. A block that failed would leave the machine as it was.
- A stuck high reading holds shots for as long as it lasts; the web UI shows the temperature.
- On a module without a screen a refused press of the brew switch shows only in the web UI and the log.
- Steam reaches the wand on purpose, so whoever starts it has to have the jug in place: hazard H-14.
