# Operating the owner's Gaggia Classic

How the owner's Gaggia Classic is used with GaggiMate on it: hot water, steam, brew and flush, Standby and the lamps, and
what each looks like in the firmware. It is for agents who ask the owner to do something at the machine: the owner uses it
daily and expects exact physical steps, not "if your machine needs it". What the machine is, part by part, after the
Gaggiuino install, and what is established about each part, is in [modded-classic.md](modded-classic.md).

## 1. Hot water

Hot water comes out of the steam wand. Put a jug under it with the tip in the water, **crack the steam knob open
(counter-clockwise) before the pump runs**, and close it again when done. Do not draw for more than 60 s at a time. The
wand is very hot, and the first jets spit.

In GaggiMate's Water mode (`PumpProcess`) the pump runs at 100 % for up to 120 s with the brew valve closed, so the steam
knob is the only way out. **A pump pressure of 10 to 11 bar in Water mode means the knob is shut**: with the knob shut,
8 s of Water mode read 10.4 to 11.4 bar and nothing flowed, with no ill effect seen (BENCH 2026-12-09,
[lab notebook](../lab-notebook/2026-12-09.md)). That the over-pressure valve holds it there is DERIVED from the flat
pressure, not seen, and a longer run against a shut knob is untested. So open the knob before the pump runs, and never let
the 120 s run out against a shut knob: stop the process (`req:process:deactivate`) instead.

Hot water heats the boiler above brew temperature. Before a shot, bring it back down: wait, flush a few times, or use **Cool
the boiler** on the web dashboard, which runs cold water out of the steam wand. No shot starts above 98 C
([ADR 53](../adr/0053-no-shot-on-an-overheated-boiler.md); in builds with `GM_BREW_GUARD`).

## 2. Steam

Steam needs the boiler at about 150 C. From brew temperature that takes about two minutes: from a 93 C boiler, with the
target at 155 C and the knob shut, the reading reached 140 C after 65 s and 154 C after another 60 s, while the heater's
output fell from 64 % to 39 % (BENCH 2026-12-09, [lab notebook](../lab-notebook/2026-12-09.md)).

To draw steam: purge the wand briefly first, then put the wand just under the surface of a jug of cold water, open the knob
when the machine says it is ready, and close the knob before lifting the wand out.

## 3. Brew, flush and the rockers

- **Flush.** A flush runs the pump for the flush duration (the `flushDuration` setting, 5 s by default) and keeps the valve
  open for 1 s more to drain (`FLUSH_PROFILE`, `FLUSH_DRAIN_DURATION_S`); on this machine it ends by itself after about
  7 s (BENCH 2026-12-09).
- **A shot against a blind basket** reaches about 8.5 bar within 25 s (BENCH 2026-12-09).
- **The rockers latch**, and `momentaryButtons` is off. The brew rocker on starts a shot and off ends it; the steam rocker
  on selects Steam and off goes back to Brew (`Controller::handleBrewButton()`, `handleSteamButton()`). A rocker that is
  already on when the link to the BlackPill comes up acts only after it has been off and on again (`GM_SWITCH_RESYNC`;
  H-08 in the [hazard log](../safety/hazard-log.md)).

## 4. Standby

The module puts the machine in Standby after 15 minutes idle (`standbyTimeout`, 900 s, the default), so a test that waits
for the owner should say so first.

The same timeout is what ends Steam mode when the steam rocker is left on. The steam process ends after 10 minutes
(`STEAM_SAFETY_DURATION_MS`) and stops only the pump; the heater holds steam temperature until the timeout puts the
machine in Standby, about 25 minutes after steam is ready. At 0 nothing ends it, so keep the timeout above 0
([ADR 24](../adr/0024-the-standby-timeout-caps-a-steam.md)).

**In Standby the first flip of the brew rocker starts no shot.** It only wakes the machine into Brew, which heats
(`Controller::handleBrewButton()`, upstream's behaviour); a shot needs the rocker off and on again. The headless module
shows nothing, so a warm machine in Standby looks on and ready, and the wake looks like a failure. That is the likely
reading of a report by the owner, a brew flip that did nothing while the power lamp went dark (lab notebook, 2026-12-10),
and possibly of the "crash" in L-212 ([lab notebook](../lab-notebook/2026-12-09.md)); neither is confirmed (DERIVED).

## 5. The lamps

The machine has two lamps, power and brew. The power lamp goes dark while the heater heats (the owner, 2026-12-10). So it
is lit in Standby, dark for minutes after a wake from a cooler boiler, and lit at temperature apart from the heater's
short pulses: the controller switches the heater in 1 s windows (`Heater::softPwm()`, `TUNER_OUTPUT_SPAN`). The lamp at
temperature is DERIVED, not observed.

## 6. When a test needs water or steam

A firmware test of the pump or heater logic needs no draw: Water mode runs the pump, Steam mode heats the boiler, and the
status shows both. Ask for the knob only when the test needs water to move, and say what to open and when.

Sources: the Gaggia Classic user manual and Whole Latte Love's Classic Pro support page ([sources.md](sources.md)); the
bench of 2026-12-09, with `gm.py` over Wi-Fi; the code named above.
