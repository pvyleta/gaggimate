# Hazard log

What on the owner's machine can hurt someone, damage the machine or the kitchen, and what stops it. One entry per hazard,
each with the same five parts: the cause, whether it can happen on this machine at all, what detects and stops it today,
what of that is established and how, and what is open. It is a plain list, not an FMEA: no scores, only a rough harm
level. Project risks that cannot hurt anyone (a licence, a build that does not boot on the bench) are not hazards; the
former ledger's risk entries of that kind are listed at the end with where each went.

Written 2026-12-10 for #211, from the fork's code on `master`, the docs in this folder, the pinned Gaggiuino sources and
Gaggiuino's install guides ([hardware/modded-classic.md](../hardware/modded-classic.md)). The rules for working on the
machine are [mains-test-rules.md](mains-test-rules.md); AGENTS.md hard rule 1 names the stops that must not be weakened.

**How to read it.**

- **Harm:** *High* fire, a burn, an electric shock, or a pressure part failing; *Medium* a one-shot fuse opens or a part is
  damaged, and the machine needs a repair; *Low* water on the counter, a spoiled shot, or a stop that needs a restart.
- **Today** means `master` on 2026-12-11. Which build the machine runs is kept in the docs'
  [README](../README.md#where-things-stand) only.
- **Limits:** the controller's limits quoted here (170 C, the failed reads, the 20 s link-loss stop, the zero-cross
  watchdog's 25 ms, the task watchdog's budgets) are copies. They are defined in
  [faults-and-watchdog.md section 1](../architecture/faults-and-watchdog.md#1-the-stops-at-a-glance).
- **Established:** VERIFIED (read in code, a datasheet or a schematic), DERIVED (worked out from those), UNVERIFIED (a
  guide or general knowledge, not checked for this machine), BENCH (seen on the machine). *Host-tested* and *sim-tested*
  name the fork's host tests (`test/fork/`) and the BlackPill sim (`fork/sim-stm32/tests/`); neither is the machine.

## The layers

A stock Gaggia Classic switches its heater with two thermostats on the boiler, one for brewing and one for steam, and has
a thermal fuse on the boiler behind them. Every Gaggiuino install removes both thermostats; the heater then runs through a
solid-state relay (SSR) that the controller switches, and the thermal fuse stays (Gaggiuino's `wiring-basics.md`). This
machine was installed that way, with a resettable cutout added in the steam thermostat's place (the owner, 2026-12-10).
So the firmware does the thermostats' job, and one thermocouple feeds both the temperature control and its cut-off. The
stops that do not depend on that reading are the resettable cutout, in series with the heater and rated 180 to 185 C,
and the thermal fuse, rated 180 C (both the owner's statements). They sit at about the same temperature, so which opens
first cannot be told: the cutout is a second stop, not one that opens early and spares the fuse.

| Layer | What it stops | Independent of the firmware | Here |
|---|---|---|---|
| The machine's power switch | Everything: the board, the module, heater, pump and valve take their mains after it | Yes | DERIVED from Gaggiuino's stock wiring guide (the board's mains comes from the brew switch's feed); UNVERIFIED for this machine |
| Resettable cutout in the steam thermostat's place | The heater, at 180 to 185 C; reset by hand | Yes | Fitted, in series with the heater, rated 180 to 185 C: the owner's statement (2026-12-10); not seen by an agent |
| Boiler thermal fuse | The heater (on the 2009 120 V schematic it sits in the neutral, so the whole machine) at 180 C; one-shot | Yes | Fitted and rated 180 C, the owner's reading (L-T94-1); not seen by an agent |
| Pump thermal fuse | A pump that overheats | Yes | Kept by Gaggiuino's installs (UNVERIFIED here) |
| Over-pressure valve (OPV) | Pump pressure above about 11 bar, back to the tank | Yes | BENCH 2026-12-09: 10.4 to 11.4 bar against a shut steam knob ([gaggia-classic.md](../hardware/gaggia-classic.md)) |
| Pull-downs on the board | Heater, SSR2 and valve outputs while the processor's pins float; the valve's only on a BlackPill without an LED on PC13 | Yes | VERIFIED, schematic (L-032) |
| Controller: boiler cut-offs | Heater, pump and valve off, latched, on a filtered reading above 170 C, or 10 of the last 20 reads failing (a read of 0 C or below counts as failed) | No | Upstream's code (L-101); H-01; limits: [faults-and-watchdog.md section 1](../architecture/faults-and-watchdog.md#1-the-stops-at-a-glance) |
| Controller: link-loss stop | Every output off after 20 s without a message from the module | No | Upstream's code (L-107); H-07; limit: [faults-and-watchdog.md section 1](../architecture/faults-and-watchdog.md#1-the-stops-at-a-glance) |
| Controller: fail-safe, task watchdog, hardware watchdog | Every output off on a fault, a stalled control task or a hung processor | No | The fork's (faults-and-watchdog.md); H-13 |
| Controller: zero-cross watchdog | The pump's gate when the mains timing stops | No | The fork's (T-71); H-05 |
| Module: standby timeout, process limits | Heating with nobody using the machine (15 minutes by default); a hot-water run (120 s), the steam pump (10 minutes), each phase of a shot (5 minutes; a profile with several phases can run longer, `BREW_SAFETY_DURATION_MS`) | No | Upstream's code; ADR 24 |

## Summary

| ID | Hazard | Harm | Can it happen here | What stops it today |
|---|---|---|---|---|
| H-01 | Boiler overheats, reading true | Medium | Yes | 170 C cut-off, task watchdog, fail-safe; the cutout and the thermal fuse |
| H-02 | Boiler overheats, reading wrong but plausible | Medium | Yes | Heater-rise check (ADR 43; in daily use, never made to trip on the machine), the standby timeout, the cutout and the thermal fuse |
| H-03 | Heater stuck on in hardware | Medium | Yes | Only the cutout, the thermal fuse and the power switch |
| H-04 | Loads switch on at power-up or reset | Low | The valve, for microseconds to milliseconds, and throughout a flash over a cable, on a BlackPill with an LED on PC13 (assumed); the rest no | Hardware, then the bootloader and each image's first instructions |
| H-05 | Pump left on when the zero-cross stops | Low | Yes | Zero-cross watchdog (T-71) |
| H-06 | Pump or valve stuck on in hardware | Low | Yes, rare | Only the power switch and the pump's fuse |
| H-07 | Outputs left on when the module goes away | Low | Yes | 20 s link-loss stop |
| H-08 | The machine starts by itself | Low | Yes | Switch resync (T-69, T-96); on the wide display, no tap from a touch over 1 s; nothing against a network user or a shorter stray touch |
| H-09 | Pump driven on a wrong pressure reading | Low | Yes | The OPV; the stale-pressure stop (T-72) |
| H-10 | Pressure or hot water where nobody expects it at idle | Low | Yes | The valve's rest state (UNVERIFIED); accepted (ADR 33) |
| H-11 | A bad firmware image on a board | Low | Yes | Release-only installs, image checks, slots with trial; outputs off throughout |
| H-12 | Electric shock while working on the machine | High | Yes | The mains rules |
| H-13 | Controller firmware faults or hangs | Low | Yes | Fail-safe, task watchdog, hardware watchdog |
| H-14 | Steam or boiling water at the group or the wand after steaming | Medium | Yes | No shot above 98 C (ADR 53); nothing against a flush |

## Hazards

### H-01: The boiler overheats while its reading is true

- **Cause.** The heater is driven past the setpoint by the controller itself: a fault in the PID or the setpoint path, a
  command that lands just after a stop (the race in faults-and-watchdog.md section 7.3, *The latch hold*), the heater task
  stalled with its pin high, or a hung processor. Also an autotune that runs too long. The optional boost warm-up
  (ADR 50) raises the module's setpoint on purpose, to at most 130 C for at most 6 minutes, well below the cut-off.
- **Can it happen here.** Yes; it is software.
- **Harm.** Medium. The boiler is sealed while the steam knob is shut, so its pressure follows its temperature: about
  4.4 bar above the air at 155 C (steam), 6.9 bar at 170 C and 9 bar at 180 C, the thermal fuse (DERIVED from steam
  tables). Above about 11 bar the OPV would open, if the boiler's pressure reaches it (UNVERIFIED).
- **What stops it today.**
  - The over-temperature cut-off: a filtered reading above 170 C (`MAX_SAFE_TEMP`) on the thermocouple task, every
    250 ms, switches heater, pump and valve off, latches until a restart and sends error 4; the module goes to Standby
    and shows "Temperature error, restart..." (upstream, `Max31855Thermocouple.cpp`, `thermalRunawayShutdown()`).
  - The latch hold: every loop pass (about 250 ms) stops again any output that a racing command switched back on while a
    stop is latched (`GmControllerHooks::holdLatch()`, the fork's, in every STM32 build).
  - The task watchdog: a heater task silent for 2 s drives every output off and resets the chip (T-05).
  - The fail-safe on every fault, and the hardware watchdog for a hung processor (T-04, T-15, T-61).
  - Autotune stops above 125 C (`MAX_AUTOTUNE_TEMP`, upstream).
  - The resettable cutout (180 to 185 C) and the thermal fuse (180 C).
- **Established.** VERIFIED in code. Host-tested: the cut-off's thresholds and window (`test_thermocouple_cutoff`,
  L-T83-1). Sim-tested: a boiler past 170 C and an open thermocouple each trip the stop, and it holds when the module
  resumes (`runaway.robot`); a stalled task, the heater's with the heater on among them, and a fault turn every output
  off (`task_stalls.robot`, `safety.robot`). BENCH: the outputs read
  off over SWD at a stop (T-13). The 170 C stop has never tripped on the machine, which is as it should be.
- **Open.** Nothing that changes the risk. Machine evidence of the cut-off (T-83): accepted, skipped on the owner's word
  (2026-12-24, #431). It cannot be tried on the machine without overheating the boiler.

### H-02: The boiler overheats while its reading looks normal

Was R-26 and R-T95-1.

- **Cause.** The reading rises too little, or not at all, while the reading stays valid:
  - the thermocouple backs out of its thread, or its thermal paste dries, and reads below the boiler;
  - its two leads short together between the tip and J4, and it reads the temperature where they touch, room temperature
    if near the board (the amplifier then reports its own cold-junction temperature);
  - an amplifier with a large offset.
- **Can it happen here.** Yes. The thermocouple sits in the hole of the removed brew thermostat (the owner, 2026-12-10),
  where Gaggiuino's guide screws it in "barely finger-tight", on a machine that a vibratory pump shakes at every shot, and
  its leads pass close to the hot boiler. A thermocouple that falls out entirely needs many turns; one that loosens a little
  and reads low does not.
- **Harm.** Medium: the PID holds the heater at full power, and the boiler heats until the cutout or the thermal fuse
  opens, roughly one to two minutes from brew temperature to the fuse (DERIVED: about 80 C at the 0.8 to 1.5 C/s measured at full power,
  faults-and-watchdog.md section 7). Insulation near the boiler takes the heat. High only if both the cutout and the fuse
  failed.
- **What stops it today.**
  - The heater-rise check (T-77, #352: a heater at 80 % or more, pump off, reading below 95 C, whose reading does not
    rise 3 C within a window of 10 to 45 s set from the autotune's step response; without one 35 s for the profiles of
    ADR 44, otherwise 45 s), on since 2026-12-12 (ADR 43; off from 2026-12-09, ADR 26). It stops every output with error
    65, latched until a restart. In the model of this boiler a sensor that comes off at brew temperature trips with the
    boiler near 132 C (a 20.9 s window; this machine's is 19.9 s), 150 C (35 s, DERIVED by interpolation) or 164 C
    (45 s). The 170 C and sensor-error cut-offs cannot see this hazard.
  - The module's standby timeout ends heating 15 minutes after the last use (900 s on this machine; 0 turns it off).
  - The resettable cutout (180 to 185 C) and the thermal fuse (180 C), whichever opens first.
  - A reading that freezes at a fault, drops to 0 C or below, or fails half its reads trips the sensor-error count
    (H-01): that covers an open or unplugged thermocouple, not a short or a loose one.
- **Established.** DERIVED (faults-and-watchdog.md section 7). The check: host-tested (40 cases,
  `test_heater_rise_guard`), sim-tested (`heater_rise.robot`). On the machine in daily use since 2026-12-13
  (UNVERIFIED: from the install's report, with no log line kept;
  [lab notebook, 2026-12-24](../lab-notebook/2026-12-24.md)); it was never made to trip there.
- **Open.** Nothing planned. A recorded run on the machine (T-93): accepted, skipped on the owner's word (2026-12-24,
  #431); daily use with the check on stands in for it. The owner remembers no error 65 in those days (a recollection,
  UNVERIFIED). The window in force is 19.9 s, from a stored autotune (BENCH, the controller's log), and the logged
  heat-ups of 2026-12-24 and 2026-12-25 needed 12 s at most, so about 8 s are left
  ([lab notebook, 2026-12-25](../lab-notebook/2026-12-25.md)). A low mains voltage is not covered: the slow version of
  the host test's model needs up to 20.5 s and would trip falsely (faults-and-watchdog.md section 7.5). A false trip
  stops the heater until a restart and shows error 65.

### H-03: The heater is stuck on in hardware

- **Cause.** The heater's SSR fails short, or a wiring fault bypasses it. Shorting is the usual way an SSR fails
  (UNVERIFIED general knowledge); Gaggiuino's parts list names an SSR-40DA, and which SSR this machine has is not
  recorded.
- **Can it happen here.** Yes.
- **Harm.** Medium: the cutout or the thermal fuse opens, whichever comes first at about 180 C. A cutout that opens
  first is reset by hand; a fuse that opens has to be replaced.
- **What stops it today.** Nothing the firmware drives can: the 170 C cut-off logs it, stops the pump and valve and shows
  "Temperature error", and the boiler goes on heating. The cutout, the thermal fuse and the power switch stop it. A stock Classic with
  a welded thermostat is the same.
- **Established.** Sim-tested: `runaway.robot` welds the SSR shut and checks that the stop comes at a reading just over
  170 C, that the controller's own heater output stays off and that the boiler goes on climbing.
- **Open.** An earlier warning, before 170 C (a boiler that keeps heating with the heater output off), would buy about a
  minute to switch off before the fuse opens. The owner chose not to file it (2026-12-10, #211).

### H-04: Loads switch on at power-up or reset, before the firmware runs

Was R-07.

- **Cause.** After a reset the processor's pins float until code sets them; PA15, the heater's, starts as JTDI with an
  internal pull-up. On a BlackPill with an LED from 3V3 to PC13, as many have, that LED pulls the valve's floating pin up.
- **Can it happen here.** For the valve, yes, briefly, on a BlackPill with a red, yellow or green LED on PC13. Any
  BlackPill may have one, so the docs assume it ([ADR 36](../adr/0036-blackpills-are-assumed-the-less-favourable-variant.md)); the owner's board was not checked. Such an LED lifts the
  floating pin to about 1.3 V, above the 1 V or less at which the valve's Darlington stage conducts; a blue LED as on
  WeAct's boards to 0.6 to 0.7 V, below it by a few tenths of a volt. For the others, no: PA15 and PA8 have 3.3 kohm
  pull-downs on the board (L-032), and against PA15's internal pull-up (30 to 50 kohm, STM32F411 datasheet) the pin sits
  at 0.33 V or less, below what the heater stage's NPN needs to conduct. PA1, the pump's, has no pull-down, but a
  floating input sources no current, and the optotriac's LED needs up to 15 mA to fire (MOC3021M datasheet). DERIVED;
  the numbers are in [the board](../hardware/gaggiuino-v3-board.md) section 4.3.
- **Harm.** Low: the valve opens with the pump off, for at most the time PC13 floats plus one mains half-cycle (about
  13 ms) after a reset or at power-up, so at worst a short spurt from the group head. Longer only while the chip is held
  in reset or runs the ROM bootloader, which happens only when flashing over a cable. With mains on, the valve can
  then stay open for as long as that lasts, and a hot boiler under pressure lets water or steam out at the group.
- **What stops it today.** The board's pull-downs, for every output but the valve on a board with such an LED. On top,
  the bootloader drives all four outputs low as push-pull within its first 34 instructions after every reset (T-30);
  every controller image does it again in `SystemInit()`, the first call of its `Reset_Handler`, about 200 instructions
  after a reset (`__wrap_SystemInit()` in `fork/stm32/lib/runtime/src/gm_failsafe.cpp`, #255), so an image without the
  bootloader leaves them floating for microseconds too, not until `setup()`; and `setup()` does it a third time
  (`fork/stm32/app/main.cpp`). Nothing in the firmware or on the board covers the time in reset and in
  the ROM bootloader: only having mains off does ([rule 1](mains-test-rules.md)). On the owner's machine that is the
  owner's call, and agents do not check it ([ADR 57](../adr/0057-agents-install-firmware-without-asking.md)).
- **Established.** VERIFIED, schematics: the V3's pull-downs and valve stage (L-032, L-012), WeAct's LED on PC13 (blue,
  1 or 1.5 kohm; V2.0 and V3.1). VERIFIED, disassembly: `Reset_Handler` calls `__wrap_SystemInit()`, which reads only
  registers and flash; every STM32 controller build fails unless that is its first call
  (`fork/scripts/build/stm32_sources.py`). BENCH, outputs read low over SWD from 2 ms after a reset (L-168). The pin's level with an LED is
  DERIVED, not measured.
- **Open.** Nothing planned. Not measured: whether one mains half-cycle moves the valve, and the pin's level on a board
  with an LED (both UNVERIFIED). The owner chose to assume the less favourable answer instead of checking a board
  (2026-12-10, [ADR 36](../adr/0036-blackpills-are-assumed-the-less-favourable-variant.md)).

### H-05: The pump stays on when the zero-cross stops

Was R-25.

- **Cause.** The zero-cross detector fails (OK1 or one of its resistors) or PA0's joint opens while mains still reaches
  the triac. GaggiMate's pulse-skip library writes the pump's gate only at a zero-cross edge, so every stop, the link-loss
  stop and the over-temperature stop included, would leave a gate that was high at the last edge high (L-196).
- **Can it happen here.** Yes; upstream has the same gap.
- **Harm.** Low: the pump runs at full power, water goes to the cup, the drip tray or the steam wand, at most to the OPV's
  pressure, until the tank is empty and the pump's fuse opens or someone switches off.
- **What stops it today.** The zero-cross watchdog (T-71): with no edge for 25 ms the gate is cut within 27 ms and error
  64 latches until a restart; an off command cuts the gate at once. On the machine's build too.
- **Established.** Host-tested (`test_zero_cross`, 20 cases), sim-tested (`zero_cross.robot`, 5 tests), the trip
  included. On the machine, on mains (BENCH, 2026-12-11, the fourth release, since removed): no false trip in a flush, in shots at
  full and part power, or through a steam heat-up and draw (T-71, #163). The trip itself has run in the sim only. The
  module names it "Pump zero-cross lost, restart..." (T-89, #180).
- **Open.** Nothing. The owner skipped the trip staged by a mains cut and the brew with no mains at boot (#163).

### H-06: The pump or the valve is stuck on in hardware

- **Cause.** The triac TR1 or the optotriac OK2 fails short (the pump runs at full power), or the valve's SSR K1 fails
  short (the brew valve stays open).
- **Can it happen here.** Yes, rarely.
- **Harm.** Low. A stuck pump moves water until someone switches off or its fuse opens; with the brew valve shut, the OPV
  sends it back to the tank. A stuck valve keeps the boiler open to the group, so steaming pushes water and steam out of
  the group head.
- **What stops it today.** Nothing in the firmware can; the power switch and the pump's fuse.
- **Established.** DERIVED from the schematic (L-011, L-012).
- **Open.** None proposed.

### H-07: Outputs stay on when the module goes away

- **Cause.** The module crashes, restarts (an update, its network watchdog) or loses J1 while a shot, a flush or steam
  runs. A phone or browser that disconnects is not this: the module goes on running the process to its end.
- **Can it happen here.** Yes; the module restarted three times after one start on mains (L-180, T-57 #149).
- **Harm.** Low: up to 20 s more of pump; the heater holds its setpoint, which is no worse than before.
- **What stops it today.** The controller stops every output after 20 s without a message (error 5, cleared by the next
  ping). When the link comes back the module ends the process and goes to Standby (L-158). The module's own limits cap
  each process.
- **Established.** VERIFIED in code (L-107, L-136). Sim-tested: `plant.robot` (the pings stop with outputs on) and
  `boot.robot` (no module at all). Since #239 the stop also comes when the link drops just before `millis()` wraps, after
  49.7 days of uptime, and neither a ping nor the stop itself can overwrite a thermal fault latched at the same moment
  (host-tested, `test/fork/test_link_watch`; faults-and-watchdog.md 1.1).
- **Accepted.** The module's standby timeout (`now > lastAction + timeout` in `Controller::loopLogic()`) is left as it is:
  across the wrap it can only put the machine in Standby early, never late, since leaving Standby sets `lastAction` again.

### H-08: The machine starts by itself

Was R-24.

- **Cause.**
  - A latching brew or steam rocker left on reads as a new press when the controller's link comes up after a restart (a
    watchdog reset, a fault, a brown-out, an update), and at power-on with startup mode Brew (L-194).
  - Anyone on the home network can start a shot, a flush, hot water or steam: the web UI and its WebSocket have no login
    (upstream's design). HomeKit needs pairing first, and MQTT only publishes.
  - On the wide touch display ([ADR 47](../adr/0047-a-wide-touch-display-replaces-the-module.md)), a touch nobody meant: a
    splash, steam, a cloth or a bad read of the touch chip presses Start, or wakes the machine from Standby into heating.
    A touch counts once it was read twice, 10 ms apart (`fork/wide/TouchGuard.h`). Water or a cloth that lies on Start
    for less than 1 s, or that the chip loses and finds again within that time, still counts as a tap when it goes away.
  - In the drinks UI, a drink with steam after it switches to Steam by itself when its shot ends, and back to Brew after
    10 minutes. Boiler Fill's pump run then waits for a touch or the next brew.
- **Can it happen here.** Yes. The owner's rockers latch. One bench power-up started a shot by itself before T-96
  (L-T96-1). By touch none was reported since the display went on the machine on
  2026-12-26 (#374).
- **Harm.** Low: hot water from the group head into the drip tray, or Steam mode heating with nobody there, which a stock
  Classic with its steam switch on does too. A hand under the group at that moment could be scalded.
- **What stops it today.** The module's switch resync (T-69, widened by T-96; `GM_SWITCH_RESYNC`): a rocker found on within
  5 s of a link-up is its state, not a press, until it has been off. Each process ends by itself (profile end, 120 s of
  hot water, 10 minutes of steam pump) and the standby timeout ends heating. On the wide
  display, a touch longer than 1 s ends without a tap on every button that starts the pump or the heater
  (`fork/ui-wide/drinks/DrinksRest.h`, #519); a held flush, which runs while it is touched, is the exception. Nothing limits
  a user on the network.
- **Established.** Host-tested (`test_switch_resync`). BENCH: with T-96, two power-ups with the brew rocker on started no
  shot, off mains (L-T96-1); not yet on mains. The touch: host-tested
  (`test_wide_touch`) and tried on a desk with scripted touches (#441). The 1 s limit: sim-tested; a wet finger, a cloth and steam are UNVERIFIED.
- **Open.** The wet finger and cloth test: the owner skipped it on 2026-12-28 (#374). The network is the owner's to
  secure; no firmware change proposed.

### H-09: The pump is driven on a wrong pressure reading

Was R-03 in part.

- **Cause.** The transducer is unplugged or fails, the I2C bus sticks, or the ADC stops converting, while a shot regulates
  on pressure or flow: the pressure controller then drives the pump harder to reach a target it cannot see (T-72).
- **Can it happen here.** Yes.
- **Harm.** Low. The OPV holds the pressure at about 11 bar, and a stock Classic runs its pump at full power on every shot,
  so this spoils a shot and hurts nobody. A stuck OPV would leave the pump's own maximum, as on a stock machine.
- **What stops it today.** T-72: a stuck bus is clocked free; a reading older than 100 ms holds a pressure or flow target
  off, and one older than 1 s ends the shot with error 66, which clears itself once readings return. On the machine's
  build too. An unplugged transducer that still converts reads 0 bar and is not caught; the OPV bounds it.
- **Established.** Host-tested (`test_pressure_guard`, `test_i2c_recovery`), sim-tested (`pressure.robot`). Not on the
  machine (T-72, #164). R-03's bench part: 500 samples a second with no errors at idle (L-155).
- **Open.** None for safety: this is a feature for good shots, not a safety stop, so hard rule 1 does not cover it.

### H-10: Pressure or hot water where nobody expects it at idle

- **Cause.** Gaggiuino opened the valve at idle to release pressure left after steaming or a shot; GaggiMate never does
  (T-81). The module's boiler fill runs the pump for 1 s with the valve shut at each module start and after Steam, also on
  a hot boiler, where Gaggiuino skipped a boiler above 85 C.
- **Can it happen here.** Yes: with the valve shut the reading reached 11.6 bar in a heat-up, and 12 bar, the top of the
  sensor's range, after a shot, then fell as the boiler cooled (BENCH 2026-12-10, [lab notebook](../lab-notebook/2026-12-10.md)).
  Whether pressure stays after steaming has not been measured. The fill is on (BENCH 2026-12-09).
- **Harm.** Low: the pressure stays on the boiler side, behind the shut brew valve and steam knob, and falls as the boiler
  cools (that a stock Classic holds it the same way is UNVERIFIED). The peak is not known: the reading is clamped at the
  12 bar sensor rating (VERIFIED, `PressureSensor.cpp`), so 12 means 12 or more. What bounds it has not been identified:
  the OPV holds about 11 bar against the pump (BENCH 2026-12-09), and whether it also relieves the water's expansion in a
  shut boiler is UNVERIFIED.
- **What stops it today.** The 3-way valve vents the group head to the drip tray whenever it is not powered, which is
  every moment outside a shot (the usual Gaggia design; UNVERIFIED for this machine). The boiler side holds its pressure
  until it cools or the steam knob is opened.
- **Established.** VERIFIED in code (T-81's reading of both firmwares); the pressure after a heat-up and after a shot,
  BENCH 2026-12-10.
- **Open.** The behaviour is accepted by the owner ([ADR 33](../adr/0033-pressure-at-idle-is-left-as-it-is.md)). Not
  known: the true peak, what bounds it, and the pressure after steaming.

### H-11: A bad firmware image on a board

Was R-17 in part.

- **Cause.** A wrong or corrupt image, an update started during a shot, or power lost during an update.
- **Can it happen here.** Yes: the module updates over Wi-Fi and brings the controller along.
- **Harm.** Low, while the outputs stay off: a board that does not start has them driven off by the bootloader, or
  without it leaves them to the board's pull-downs, which do not hold the valve on a BlackPill with an LED on PC13 (H-04).
- **What stops it today.** The module installs only the fork's releases and test builds (T-02); the controller image is
  checked before the bootloader takes it, runs on trial, and falls back to the other slot if it is not confirmed (SQ-02);
  an update is refused while a process runs and starts by switching every output off (firmware-update.md 7.6). A new
  module image runs on trial too, and goes back to the previous one if it restarts or is not on its network with its web
  server up within its first minutes ([ADR 39](../adr/0039-a-new-module-image-is-kept-only-once-healthy.md)).
- **Established.** BENCH: an update through the module, off mains (T-32) and on mains (L-180). Host- and sim-tested
  (firmware-update.md 11.6).
  BENCH, off mains, 2026-12-11: bootloader v3 on the board (#219) and the module's rollback (#148).
- **Open.** None.

### H-12: Electric shock while working on the machine

Was R-08.

- **Cause.** The board carries mains next to its low-voltage side. Probing or touching it while the machine is plugged in.
- **Can it happen here.** Yes, during bench work.
- **Harm.** High.
- **What stops it today.** The mains rules ([mains-test-rules.md](mains-test-rules.md)): bring-up and cable flashing with
  the machine unplugged at the wall, probing on mains only with an isolation transformer and an RCD, updates over Wi-Fi.
  On the owner's machine the owner, who does the hands-on work, decides on them, and agents do not check them
  ([ADR 57](../adr/0057-agents-install-firmware-without-asking.md)).
  On the board, optocouplers and an SSR separate the mains side from the processor (L-031).
- **Established.** The rules; the separation from the schematic (L-031). Whether the kitchen circuit has an RCD is not
  recorded.
- **Open.** None.

### H-13: The controller's firmware faults or hangs

Was R-16.

- **Cause.** A stack overflow, a memory error, a stalled task or a hung processor. The STM32 port's run-time is new: stack
  sizes, the 16-bit ADC timer and the J1 receive path were never exercised by upstream.
- **Can it happen here.** Yes.
- **Harm.** Low while the stops below work; a stall that left the heater on is H-01.
- **What stops it today.** The fail-safe drives every output off on every fault, a failed assertion, a stack overflow, a
  failed allocation and every unused interrupt (T-04, T-15); null-pointer reads, division by zero and stack overflows into
  guard regions fault at once (T-61); the task watchdog resets the chip when the loop, heater, thermocouple, ADC or pump
  task, or a rocker task, misses its mark (T-05, T-83); the hardware watchdog resets
  a hung processor; the next boot reports what stopped it (T-15).
- **Established.** Host-tested and sim-tested (`safety.robot`, `task_stalls.robot`, `fault_traps.robot`,
  `reset_flags.robot`). BENCH: the outputs read off over SWD at a stop (T-13); daily use on mains since
  2026-12-07 (L-167); the traps and a stalled rocker or heater task on the board, off mains, 2026-12-11 (#219).
- **Open.** Nothing planned. A day of use with the rocker tasks watched: accepted on the owner's word (2026-12-24, #431);
  daily use since 2026-12-12 stands in for it. A stalled pump task with its gate on, which needs mains: accepted,
  skipped on the owner's word (same day); it passes in the simulator, and the same stop was seen on the board off mains
  for the heater and brew-switch tasks (#219).

### H-14: Steam or boiling water comes out after steaming

- **Cause.** The boiler stays far above brew temperature after steam: 157 C on return to Brew, and about 17 minutes to
  93 C (BENCH 2026-12-24, #380). Water let out then leaves partly as steam.
- **Can it happen here.** Yes, after every steam session, by a shot, a flush, or cooling the boiler.
- **Harm.** Medium: a scald at the group head or the wand.
- **What stops it today.** The module starts no shot above 98 C, or above a hotter profile's target plus 2 C
  ([ADR 53](../adr/0053-no-shot-on-an-overheated-boiler.md)). Cooling goes out of the steam wand, starts only after a
  person confirmed where the steam comes out, and ends by itself within 180 s, or within 40 s of the reading falling by
  less than 3 C (below about 105 C; a hotter boiler falls faster than that with no water at all). It pumps at 1 bar, and
  the texts say to open the wand slowly: after a heat-up the closed boiler holds about 11 bar, which the module cannot
  let out except at the group. A flush is held only during a boost warm-up (ADR 50): after steam it lets steam out at
  the group.
- **Established.** Host-tested (`test_brew_guard`) and sim-tested (`BrewGuardTests`), against a simple boiler model. BENCH
  2026-12-25 (#488), at 2 bar: a shot refused at 118 C from the web UI and the brew switch; a cooling from 106 C gave
  steam for about 10 s, then water, and ended by itself after 27 s and 190 ml.
  BENCH 2026-12-26 (#499), at 1 bar: from 144 C only steam left the wand for the first 45 s, then water; it ended by itself
  at 94 C after 90 s and 163 ml. It now stops earlier, up to 5 C above the target (ADR 53).
  BENCH 2026-12-28 (#499), at 1 bar: from 154 C only steam for the first 70 s; the limit of then 90 s ended it at 112 C. The
  boiler fell below 98 C by itself within a minute.
  A second one, started at 99.4 C, ended by itself after 20 s and 56 ml; the lowest reading was 92.9 C for a target of 93 C.
  A third, from 114 C, ended by itself after 39 s and about 130 ml, at a reading of about 97 C; the lowest was 90.6 C.
  The web UI's cooling below 50 C has the same limits since #689; until then its page ended it.
- **Open.** On the machine: a cooling with the knob opened slowly, which ended too early before (#524).

## Former risk entries

The former ledger's risk entries, as they stood on 2026-12-09, and where each went. The ones that can hurt someone are the
hazards above; the rest are project risks, most of them closed.

| ID | The risk | Where it went |
|---|---|---|
| R-02 | The board's ADC might be an ADS1115 where the build expects an ADS1015 | Closed: the boot check found an ADS1015 (L-155). Not a hazard |
| R-03 | I2C too slow or marginal for 500 samples a second | Closed at idle (L-155); the safety part is H-09 |
| R-04 | Pump dimming on the wrong zero-cross timing | Closed: 99 and 100 edges a second at a power-on on mains (L-180), and the pump has run daily since. A wrong phase spoils pump control, it switches nothing it should not. Not a hazard |
| R-05 | No board configuration matches and the controller reboots forever | Not a hazard: the outputs stay off. The V3 build's own check that could cause it is removed (ADR 30, #238) |
| R-07 | Outputs float at power-up | H-04 |
| R-08 | Mains on the board; a firmware fault could leave the heater on | H-12 and H-01 |
| R-09 | GaggiMate's licence | Not a hazard: CC BY-NC-SA 4.0, personal use (AGENTS.md, Documentation conventions) |
| R-10 | The Eagle file of the V3 board is marked work in progress | Closed: bring-up checked each input and output (T-12, T-13) |
| R-16 | The STM32 port's run-time is unproven | H-13 |
| R-17 | An update from the web UI could break the drop-in | Closed by T-02 and the fork's releases; the update path is H-11 |
| R-18 | The BlackPill's crystal might not be 25 MHz | Closed: STM32F411CE, USB enumerates (L-155) |
| R-19 | The SD breakout might not work in SD_MMC mode | Open, not a hazard: it failed (L-157); history stays on flash |
| R-20 | The module's UART roles were derived, not read | Closed: the link is up (L-157) |
| R-21 | Rollback depends on Gaggiuino's files and the loader | Accepted, not a hazard ([rollback.md](../runbooks/rollback.md)) |
| R-22 | A paused USB terminal could stall the control tasks | Closed by T-17: the log drops a line instead of waiting |
| R-23 | Log frames on J1 could delay protocol frames | Closed for the controller (L-167) |
| R-24 | A latching rocker left on starts the machine after a controller restart | H-08 |
| R-25 | The pump's gate stays on when the zero-cross stops | H-05 |
| R-26 | A reading that rises too little passes every cut-off | H-02 |
| R-T95-1 | With the heater-rise check off, a thermocouple off the boiler or shorted reads room temperature | Closed by ADR 43 (the check is on); H-02 |
