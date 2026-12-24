# 50. An optional boost warms the group head, learned from the heater's duty

- **Status:** Proposed (behind a setting, off by default). One cold start ran on the machine on 2026-12-24 with an
  earlier build (`v1.10.0-g441be67`); the current learning has not.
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
   the target barely, one whose group is already warm not at all. The boost ends at once on a shot or any process, a
   mode or target change, a bad reading, or after 6 minutes. Without a learned value `C` starts at `2 / rate`, below
   what the owner's machine learned.
4. **Learning:** back at the target, the duty is averaged per 2 minutes; a three-point exponential fit gives the steady
   duty and the heat the group still takes. That heat, counted from when the boiler is back at the target, times 1.5 (two
   thirds of the extra boost heat reach the group before the boiler is back), added to the heat the boost delivered,
   gives the sample; a boost cut by its time limit teaches too. The gain was 3 until the first cold start on the
   machine: a model fitted to it overcorrected with 3, holding 130 C for minutes and overheating the group. The last 5 samples are
   kept (`gw_c`); `C` is their mean, without the highest and lowest once there are 5. A sample outside the boiler alone
   (`1 / rate`, from the autotune's rise) to 6 times that counts as the bound: the first cold start on the machine
   (2026-12-24) gave 4 times with the old gain, which a drop threw away.
5. **Shots wait:** from the start of the boost until the boiler has coasted back to the target, the module refuses a
   shot or a flush, and the web dashboard says why. Boosted water would leave the group as boiling water and steam.
   Steam and hot water from the wand stay allowed (the owner, 2026-12-24: the wand is expected to be hot). A boost cut
   short, by a new target, a trip to Steam or Water, or the setting turned off, holds them just the same until the
   boiler is down at the target, judged back in Brew. A boiler not back 10 minutes after the boost, such as on a stuck reading, frees them again.
6. **Warm:** the fit says less than 0.3 % of duty (about 4 W) is still going to the group. The log says so; the drinks
   UI (#369) will show it.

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
- The build changes what the heater is driven to when the setting is on: installing it needs the owner's yes and the
  set-up of the mains rules (AGENTS.md hard rule 5). Its first runs on the machine are the test: a cold-start log with a
  thermometer in the group.
- While it boosts, the module shows the boiler above the target temperature, and shots and flushes wait. Only the web
  dashboard says why; a display with a screen just does not start them.
