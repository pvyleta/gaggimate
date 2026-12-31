# 50. An optional boost warms the group head, learned from the heater's duty

- **Status:** Accepted: the owner had pull request 388 merged on 2026-12-24 (behind a setting, off by default). Two starts ran on the machine on 2026-12-24: a cold
  one with an earlier build (`v1.10.0-g441be67`), and one from 59 C with `v1.10.0-g18d4585`, which had the current
  learning but not the group estimate of point 6 (#380, comment 8031305153).
- **Date:** 2026-12-18
- **Decided by:** Owner, in the discussion of #380 (2026-12-17 and 2026-12-18)

## Context

The boiler of a Gaggia Classic reaches brew temperature in about 5 minutes; the brass group head behind it takes 15 to
20, so the first shot after a cold start comes from a cold group. Heat reaches the group only through the boiler, at a
rate set by their temperature difference, so a hotter boiler warms it faster. The owner asked for a warm-up built on the
machine's heat balance and learned on the machine, with little stored data, that prefers too little heat to too much.

The analysis on #380 compared a two-mass model with a fitted observer against a heat budget, and boost temperatures from
110 to 150 C in a simulation of this machine (DERIVED, not measured): above about 130 C the gain is small, because the
extra heat must leave the boiler again before the shot.

## Decision

1. **A setting, "Boost Warm-up"** (`gw_on`, off by default), in every display that drives the machine over J1
   (`[j1_display]`: the module and the wide display) and in both simulators (`GM_GROUP_WARMUP`). The controller is
   unchanged: the display only sends a different setpoint.
2. **When:** on a start from standby or boot in Brew, with the boiler more than 5 C below the target and a boost of at
   least 1 C above it. A start that finds a process running, such as the Boiler Fill plugin's pump run at power-on,
   waits up to 15 s for it to end, then hands over to plain heating.
3. **How:** the boiler's setpoint is `target + (C * rate - 1) * (target - offset - T0)`, at most 130 C (raw), until the
   heater has delivered `C * (target - T0)` full-power seconds, then the target; the boiler coasts down into the group.
   The boost temperature assumes a steady start (boiler and group at `T0`): the boiler's heat above the target, at
   `1 / rate` full-power seconds per kelvin, covers what the rest of the machine needs up to the group's steady
   temperature, which lies the Temperature Offset below the target. A cold start boosts to the cap, a start close to
   the target barely, one whose group is already warm not at all. The boost ends at once on a shot or any process but
   a grind, a mode change, a bad reading, or after 6 minutes. A new brew temperature, such as another profile picked,
   does not end it: the warm-up goes on towards the new target and holds shots until the boiler is down at it, since
   ending it would free shots at once on a cold group; that morning teaches nothing. Without a learned value `C` starts at the machine profile's
   factor over `rate` (table below), or at `1.6 / rate` for a machine without one. `rate` is the autotune's measured
   rise; without one it is the profile's rate from the table, else 1.2 C/s. The heater-rise check's per-profile step
   (ADR 44) is not used: it errs slow on purpose, and a slow rate would oversize the boost.
4. **Learning:** back at the target, the duty is averaged per 2 minutes; a three-point exponential fit gives the steady
   duty and the heat the group still takes. That heat, counted from when the boiler is back at the target, times 1.5 (two
   thirds of the extra boost heat reach the group before the boiler is back), added to the heat the boost delivered,
   gives the sample; a boost cut by its time limit teaches too. The gain was 3 until the first cold start on the
   machine: a model fitted to it overcorrected with 3, holding 130 C for minutes and overheating the group. The last 5 samples are
   kept (`gw_c`); `C` is their mean, without the highest and lowest once there are 5. A sample outside the boiler alone
   (`1 / rate`) to 6 times that counts as the bound: the first cold start on the machine
   (2026-12-24) gave 4 times with the old gain, which a drop threw away.
   A morning cut short by a shot or a mode change, after at least two full buckets at the target with the duty still
   falling, gives a lower bound instead: the last bucket's mean lies above the steady duty, so the heat above it since
   the boiler got back is less than the group took. It is kept only when above the `C` in use, so short mornings
   raise `C` (in the fitted model with a shot 10 minutes in: from 1.08 to 1.50 s/K in five mornings, against 1.81
   from quiet ones) and never past what a quiet morning would teach; only a quiet morning can lower it.
5. **Shots wait:** from the start of the boost until the boiler has coasted back to the target, the module refuses a
   shot or a flush, and the web dashboard says why. Boosted water would leave the group as boiling water and steam.
   Steam and hot water from the wand stay allowed (the owner, 2026-12-24: the wand is expected to be hot). A boost cut
   short, by a trip to Steam or Water, or the setting turned off, holds them just the same until the
   boiler is down at the target, judged back in Brew. A boiler not back 10 minutes after the boost, such as on a stuck reading, frees them again.
   A brew switch turned on during the hold is ignored, not remembered (the owner, 2026-12-24): the switch reports only
   its flips, so a switch left on starts no shot when the hold ends; it has to go off and on again.
   A run with a cool target (50 C raw or less, as the calibrations, tube fill and the web's cooling run use) is not
   held, even mid-boost, and its start ends the boost: on 2026-12-25 a boost begun during an install held the
   kitchen-scale calibration (30 C) on a 32.6 C boiler, waiting for it to fall to 30.5 C. Until 2026-12-29 a boiler
   above 50 C still held it; the owner wants the tube fill to start from Standby whatever the warm-up did (#606). The
   boiler check (`fork/display/BrewGuard.h`) still refuses a run through the group above 98 C. A flush has no such check,
   so a boiler above 50 C still holds it.
   A utility profile (backflush, descale) is not held either, and its start ends the boost too: a backflush needs no
   warm group (the owner, 2026-12-31). The boiler check limits a backflush. It does not limit a descale, which draws no
   water through the group: it goes out of the steam wand, where boosted water is allowed.
6. **Warm:** the fit says less than 0.3 % of duty (about 4 W) is still going to the group. The log says so; the drinks
   UI (#369) will show it.
   The status gives the UIs the phase (`gwp`), the boost's seconds left at full power (`gwb`, nothing about the coast),
   the seconds until the group is warm (`gwt`, -1 when unknown, 0 when warm), the estimated group temperature (`gwe`,
   shown °C, -1 when nothing watches the group; within about 8 °C of the model's group once shots are free, 8.1 °C at worst on a group a quarter heavier, DERIVED) and the group (`gwg`). `gwt` runs the
   group estimate forward from the coast on: the boiler coasts down with the heater off, giving its heat to the group
   (`C * rate - 1` times the boiler's heat capacity) and about 3 % duty to the room, then the group closes in on steady.
   It is unknown while boosting, since the heat still to come is not known, and on a start without a boost until the fit
   says warm. It never counts up, except after a new brew temperature, and when the forward run says less it drops to that; it is 0 only
   once the group counts as warm, and a count that ran out early stays at 1. In the model it starts within 2 minutes of the real time
   on the fitted group and within 3 with the group a quarter heavier or lighter (DERIVED). `gwg`: warming while the warm-up watches, warm once the fit says so, unknown when nothing watches it
   (feature off, a start without a boost cut short before the fit). After a boost the group is judged from an estimate instead, so that
   the UIs hear "warm" sooner (the owner, 2026-12-24: fast matters more than precise): the group follows the boiler's
   reading, less the Temperature Offset, with a 220 s time constant (the fitted Classic, DERIVED), starting at the
   boiler's temperature, and is warm within 1.5 C of that once the boiler is back at the target. The duty fit needs
   three 2-minute buckets after the landing, so it cannot say warm sooner than 6 minutes after it: on the half-warm
   test of 2026-12-24 it said warm at 12.0 minutes, while the heater's duty showed the group nearly warm at 6 (BENCH,
   #380 comment 8031305153); the estimate, replayed on that log, says 7.6 (DERIVED). In the model it calls the group warm with the group 1.5 to 4 C short of
   steady, whether the group's heat capacity is as fitted or a quarter off either way, and once learned about
   6 minutes sooner than the fit on a cold start. The fit keeps running for learning. A start while hot has no boost
   to go on and is unknown until the fit says warm, since its group may well be warm; the estimate goes on from there.
   Since 2026-12-28 (#573) the estimate runs until standby: a shot, a flush or a trip to Steam or Water ends the boost
   and the learning as before, but not the estimate, and a new brew temperature after the warm-up has the group judged
   and counted down for it, without a boost and without holding shots. While the group is
   warming, the web dashboard's brew button asks for a second press (the owner, 2026-12-24); the physical brew switch
   brews at once.


### First guess per machine profile

The factor is 90 % of (boiler + group) / boiler in heat capacity, with the portafilter in, so that the first boost
undershoots what learning settles on. The group's share is scaled from the owner's Classic. The machine kept no
sample (its one cold start was dropped, see Consequences), but the two-mass model fitted to that start's log learns
about `1.83 s/K`, or `2.7 / rate` at its 1.48 C/s (DERIVED, 2026-12-24, #380). That is more than the fitted group's
1200 J/K over the boiler's 920 J/K, because the group's loss to the air and its lag behind the boiler both add to the
heat a warm-up takes. So the 1.5 kg of group and portafilter count as about 1560 J/K, or 1040 J/K per kg (DERIVED). The machine's own autotune rate turns the factor into `C`, so a heater of another wattage needs no entry.
A customized machine (no profile selected) and dual boilers start at `1.6 / rate`, the Silvia's value, the lowest in
the table; so does the Dedica, whose thermoblock has no boiler for the model.

| Profile | Boiler | Water | Group + portafilter | (B + G) / B | Factor |
|---|---|---|---|---|---|
| `gaggia-classic` | aluminium, 550 g (owner, BENCH) | 100 ml (UNVERIFIED) | 1.5 kg brass (estimate) | 2.7 (fitted model) | 2.4 |
| `gaggia-classic-pro` | aluminium as above, or brass 1.35 kg in the Classic UP ([service manual][up]: brass, 120 ml, VERIFIED) | 105 ml operating ([CoffeeGeek][evo], VERIFIED) | as the Classic | 2.6 with brass | 2.3 |
| `rancilio-silvia` | brass, about 1.5 kg (estimate) | 300 ml ([Rancilio][silvia], VERIFIED) | 0.9 kg group ([Home-Barista][hb], VERIFIED) + 0.55 kg (estimate) | 1.8 | 1.6 |
| `delonghi-ecp` | stainless, about 350 g (estimate) | 180 ml ([101coffeemachines][ecp], UNVERIFIED) | 0.75 kg, 51 mm (estimate) | 1.8 | 1.6 |

Without an autotune, `rate` is the profile's: heater power over the boiler-plus-water heat capacity above, rounded up to
the fastest of the profile's boilers, so that the boost errs small (DERIVED; the heater powers are UNVERIFIED). Classic
and Classic Pro 1.5 C/s (the owner's autotune measured 1.48, BENCH; 1370 W on a brass boiler gives 1.44); Silvia
0.65 C/s (1100 W on about 1800 J/K gives 0.60); ECP 1.2 C/s (1100 W on about 930 J/K).

Heat capacities used: aluminium 0.9, brass 0.38, stainless steel 0.5 and water 4.18 J/(g K). In the two-mass model
(group conductance scaled with its mass from the owner's fit) each factor keeps the group within about 2 C of its steady
temperature with the portafilter out on the first morning. A default of `2 / rate` would overheat a Silvia's group by
about 11 C and an ECP's by about 6 C that morning (DERIVED). With `1.6 / rate` a Classic gains little on its first morning (14.4 instead of 14.6 minutes) and
learns its own value from the next.

[up]: https://www.wholelattelove.com/cdn/shop/files/Service_Manual_GAGGIA_CLASSIC_UP_REV00_EN.pdf
[evo]: https://www.coffeegeek.com/reviews/gaggia-classic-evo-pro/
[silvia]: https://www.ranciliogroup.com/rancilio/silvia/silvia
[hb]: https://www.home-barista.com/silvia-flash-review.html
[ecp]: https://101coffeemachines.info/delonghi/ecp/amp

## Consequences

- First cold start on the machine (BENCH, 2026-12-24, log in #380 comment 8026655124): with the old first guess the boost ran only about 15 s longer
  than plain heating and the group was warm after about 15 minutes, as without it. A two-mass model fitted to that log
  (DERIVED: group about 1200 J/K, boiler to group about 5 W/K, autotune rate 1.48 C/s) is warm in about 8 minutes
  instead of 15 from the second morning on, with no overshoot of the group, and shots wait about 6 minutes. A start
  that is left alone teaches; a shot before the fit ends drops that morning's sample and keeps `C`. A machine run without the portafilter after learning with it gets
  too much heat (group about 9 C above its steady temperature in the model): keep the portafilter in while it warms.
- Safety: the 130 C cap is below the steam temperature the boiler reaches daily (about 150 C), far below the 170 C cut-off and
  the 180 C fuse. Every controller stop is untouched; a module that stops talking is caught by the 20 s link-loss stop
  as before. The heater-rise check sees the same climb as a steam heat-up.
- The build changes what the heater is driven to when the setting is on: installing it needed the owner's yes until
  [ADR 57](0057-agents-install-firmware-without-asking.md). Its first runs on the machine are the test: a cold-start log with a
  thermometer in the group.
- While it boosts, the module shows the boiler above the target temperature, and shots and flushes wait. Only the web
  dashboard says why; a display with a screen just does not start them.
