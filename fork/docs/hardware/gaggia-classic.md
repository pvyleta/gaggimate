# The owner's Gaggia Classic: how to run it at a test

For agents who ask the owner to do something at the machine. The owner uses it daily and expects exact physical steps, not
"if your machine needs it". Written 2026-12-09 from the Gaggia Classic manuals and Whole Latte Love's Classic Pro support
page (the owner's machine is a Gaggia Classic, not a Classic Pro: the owner, 2026-12-10; its year is not recorded; the
fork's machine profile is `gaggia-classic`, upstream's revision 1) and from the bench that day (BENCH, `gm.py` over Wi-Fi).

## Operating it

- **Hot water** comes out of the steam wand. Put a jug under it with the tip in the water, **crack the steam knob open
  (counter-clockwise) before the pump runs**, close it again when done. Do not draw for more than 60 s at a time.
  The wand is very hot, and the first jets spit.
  - In GaggiMate's Water mode (`PumpProcess`) the pump runs at 100 % for up to 120 s with the brew valve closed. The steam
    knob is the only way out. **A pump pressure of 10 to 11 bar in Water mode means the knob is shut** (BENCH 2026-12-09:
    8 s at 10.4 to 11.4 bar, nothing flowed, no ill effect seen). That the over-pressure valve is what holds it there is
    DERIVED from the flat pressure, not seen, and a longer run against a shut knob is untested. So open the knob before the
    pump runs, and never let the 120 s run out against a shut one: stop the process (`req:process:deactivate`) instead.
  - Hot water heats the boiler above brew temperature. Before a shot, bring it back down: flush a few times, or wait.
- **Steam** needs the boiler at about 150 C. BENCH 2026-12-09: from a 93 C boiler, 140 C after 65 s, 154 C after another
  60 s with the target at 155 C and the knob shut; heater output fell from 64 % to 39 % as it got there. To draw steam:
  jug of cold water, wand just under the surface, open the knob when the machine says it is ready, close it before
  lifting the wand out. Purge the wand briefly first.
- **Brew and flush.** A GaggiMate flush ends by itself after about 7 s. A shot against a blind basket reaches about 8.5 bar
  within 25 s. The owner's rockers are latching, and `momentaryButtons` is off (R-24).
- **Standby.** The module puts the machine in Standby after 15 minutes idle (`standbyTimeout` 900 s), so a test that
  waits for the owner should say so first. The same timeout is what ends Steam mode when the steam rocker is left on,
  about 25 minutes after steam is ready; at 0 nothing ends it, so keep it above 0 (D-T82-1).
  - **In Standby the first flip of the brew rocker starts no shot.** It only wakes the machine into Brew and heats
    (`Controller::handleBrewButton`, upstream's behaviour); a shot needs the rocker off and on again. The headless module
    shows nothing, so a warm machine in Standby looks on and ready, and the wake looks like a failure: the owner's report of
    2026-12-10 ("flipped brew, nothing happened, the power lamp went dark") is this (DERIVED from the code and the lamp
    below; nothing recorded shows the module was in Standby at that moment). BENCH, read afterwards: no fault in the
    controller's log, and both boards next started together from a power-on (`reset=por,bor,pin`) with the boiler at
    66 C. A wake resets neither board, so that power-on came after the flip, probably the owner switching the "dead"
    machine off and on; it neither supports nor contradicts the wake. The "crash" of 2026-12-09 (L-212) fits it too,
    UNVERIFIED.
- **Lamps.** Two: power and brew. The power lamp goes dark while the heater heats (the owner, 2026-12-10), so it is lit
  steadily in Standby and at temperature, and dark for minutes after a wake from a cooler boiler.

## Hot water and steam are not needed by a firmware test

The pump and heater logic can be checked without a draw: Water mode runs the pump, Steam mode heats the boiler, and the
status shows both. Ask for the knob only when the test needs water to move, and say what to open and when.

## Open

- Which year of Classic is it (solenoid, boiler)? Record it here the first time it is read off the machine or the manual.
- The boiler's thermal fuse is Q-16.

Sources: the Gaggia Classic user manual (manualsdir.com and manualslib.com copies), Whole Latte Love's
[Gaggia Classic Pro support page](https://www.wholelattelove.com/pages/support-product/gaggia-classic-pro).
