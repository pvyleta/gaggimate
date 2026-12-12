# 44. Machine profiles bring a heater-rise window until the autotune measures the boiler

- **Status:** Accepted; amends ADR 43
- **Date:** 2026-12-13
- **Decided by:** Owner, in the discussion of [#358](https://github.com/pvyleta/gaggimate/issues/358) (2026-12-13)

## Context

Without an autotune's step response the heater-rise check waits 45 s (ADR 43), sized for the slowest boiler. Most users
pick a machine profile and never run the autotune, so on a small, fast boiler a thermocouple that comes off lets the
boiler heat for 45 s before the stop.

## Decision

1. Before an autotune, the module sends the controller a step response for the selected machine profile
   (`fork/display/ProfileBoilerStep.h`, `GM_PROFILE_BOILER_STEP`) in place of an empty `boilerStep` setting. An
   autotune's own step response always wins.
2. The Gaggia Classic, the Classic Pro / Evo / E24 and the DeLonghi Dedica get 14 s, 8.5 s and 1 C/s, which the window
   rule turns into 35 s. Every other profile keeps 45 s.
3. The values err long: a missed early stop is what every GaggiMate had before, and a false one stops the machine.

The estimates behind them (UNVERIFIED, from published boiler sizes and heater power and the profiles' PID gains):

| Profile | Boiler, heater | Rise at full power | Dead time | Window estimated | Default |
|---|---|---|---|---|---|
| Gaggia Classic, Classic Pro / Evo / E24 | aluminium 80 to 100 ml (E24: brass, about 130 ml), 1200 to 1300 W | 1.2 to 1.5 C/s | about 9 s | 20 to 30 s | 35 s |
| DeLonghi Dedica | aluminium thermoblock, 1300 W | 1.5 to 2.9 C/s | 3 to 8 s | 15 to 25 s | 35 s |
| DeLonghi ECP | stainless, 180 ml, 1100 W (120 V: 1000 W), sensor clamped to a stud | 0.7 to 1.1 C/s | 10 to 30 s | up to 45 s | 45 s |
| Rancilio Silvia | brass, 300 ml, 1100 W | 0.45 to 0.6 C/s | 12 to 15 s | 35 to 45 s | 45 s |
| Dual boilers | | | | | 45 s; heater coordination at 120 V holds the brew heater off at full output |

The owner's Gaggia Classic measured 9 s, 4.6 s and 1.48 C/s (T-27), a 20.9 s window.

## Consequences

- A user who selected one of the three profiles gets 35 s on the next connect, without re-applying it.
- The profiles' JSON files and their fingerprints are unchanged, so no reload prompt writes the profile's gains over
  autotuned ones (T-28).
- In the model of the owner's boiler (faults-and-watchdog.md 7.5), a sensor that comes off at brew temperature trips with
  the boiler near 150 C at 35 s (DERIVED: interpolated between 132 C at 20.9 s and 164 C at 45 s; no host test runs
  the model at 35 s), against about 164 C at 45 s.
- The stock display and controller images do not change.
