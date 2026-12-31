# The machine drill

A standard check of the machine that the owner runs by hand, in about 10 minutes, with no coffee:
`fork/scripts/bench/drill.py` ([#286](https://github.com/pvyleta/gaggimate/issues/286)). The owner works the rockers and
the steam knob; the drill reads the machine over Wi-Fi as it goes, says what to do next, notices when it is done, checks
what the machine did and says when to stop. It sends no mode, brew or flush command, so the rockers are what is
tested; the one thing it changes is the shot history, where it deletes the blind shots it made (section 3). Run it after
a new release, after a fix to the controller, or whenever the machine seems off.

## 1. Before

- The machine on mains, on the home Wi-Fi, in normal use. No cable to the PC.
- Water in the tank, the drip tray in place, the blind basket at hand, a cloth for the wand.
- Both rockers OFF, the steam knob shut.

## 2. Run it

In PowerShell, from the repository's folder:

```powershell
python fork\scripts\bench\drill.py
```

Then do what each yellow `>>>` line says. The live line at the bottom shows the readings; green PASS, yellow WARN and
red FAIL lines come as each check ends, and any warning or error line in the controller's log shows at once. Nothing
needs Enter, and nothing times out: each step waits as long as it takes for the readings to show what it asked for, and
where a knob has to close again the drill says when. If what it waits for does not come, press Esc. A slow heat-up or
pressure build is a WARN with the time it took, not the end of the step.

| Key | |
|---|---|
| Esc | End this step: what it was waiting for is recorded as not seen (FAIL where a rocker did nothing, WARN otherwise); an open knob gets its close prompt and a running shot its stop prompt |
| q | Stop the steps and go to the final checks |

## 3. The steps

`python fork\scripts\bench\drill.py --list` prints them; `--steps blind,steam,steam-off` runs some.

| Step | The owner | The drill checks |
|---|---|---|
| wake | From Standby: brew rocker ON, then OFF | Brew mode, and no shot started |
| heat | Nothing; put the blind basket in the portafilter | Reaches brew temperature, the heater drove it |
| blind | Portafilter with the blind basket in; brew rocker ON, then OFF when told | The shot starts, about 8.5 bar, under 12.5 bar, the shot and pump stop with the rocker |
| bleed | Wand over the drip tray; brew rocker ON; when told, open the steam knob a quarter turn, then close it; rocker OFF | The pressure falls or the flow rises with the knob open, and comes back when it closes |
| steam | Steam rocker ON, knob shut | Steam mode and target, reaches steam temperature, no big overshoot, stays under 165 C |
| draw | Wand over the drip tray: knob open, shut when told | The boiler reading drops 2 C from its highest point, the heater brings it back up |
| steam-off | Steam rocker OFF | Brew mode and the brew target again |

The drill ends with steam. Nothing pumps water after it: through a boiler at steam temperature the water flashes to
steam at the group. The boiler cools to brew temperature by itself in Brew; no shot until it has.

After a blind shot the pressure reading can stay near 11.5 bar: the sensor reads the line into the boiler, which the
three-way valve does not vent, and the sealed boiler keeps heating (BENCH 2026-12-11; where the sensor is mounted is
DERIVED from that, [modded-classic.md](../hardware/modded-classic.md)). The drill records it as INFO, not a check.

Through every step: no error code, no reading near the 170 C cut-off (a copy of the limit in
[faults-and-watchdog.md section 1](../architecture/faults-and-watchdog.md#1-the-stops-at-a-glance)), no change of the
controller link, no pressure stuck at one value while the pump runs, and no 0 bar in the middle of a shot.

**Final checks**, also run alone after days of normal use with `python fork\scripts\bench\drill.py --check`: the
machine's error code; the controller's log for a fail-safe stop report, a task-watchdog stop (#174), a zero-cross trip
(#163), error 66 or a gap in the pressure samples or ADC errors (#164), and watchdog resets; and each shot's pressure
graph for a drop to 0 bar. The module keeps only the newest 256 KB of the controller's log
([remote-log.md](../architecture/remote-log.md)), and the controller's 10 s reports fill that in well under a day, so a
line from earlier in days of use is gone: `--check` reads the whole ring and says which span it covered (the controller's
own ms stamps). Run it soon after anything odd. A fail-safe stop report does not last either: the controller marks it
seen once the module has taken it into the ring at that boot, and clears it at the next boot
([faults-and-watchdog.md](../architecture/faults-and-watchdog.md) section 5.3), so after that it lives only in the ring.
A PASS of `--check` covers only the span it names; what lasts is a latched error code and the shot files. For days of
use, keep `fork/scripts/bench/remote_log.py` writing the log to a file on the PC; it misses what comes while the PC
sleeps.

The drill deletes its own blind shots from the shot history at the end (`--keep-shots` keeps them). If it could not
read the shot list at the start, it cannot tell its shots from yours and deletes none.

## 4. After

The last lines say PASS, WARN or FAIL and where the report went: `~/gaggimate-drills/<date-time>-drill.md`, with
`-readings.jsonl` (every status) and `-controller.log` next to it. Tell the agent "drill done" and the report's path; it
reads the files from there. They stay outside the repo (AGENTS.md hard rule 4).

A WARN is a reading outside what the drill expects, not a fault: the limits are first guesses fitted to this Classic
(BENCH values in [gaggia-classic.md](../hardware/gaggia-classic.md)) and are tuned as runs come in. A FAIL is an error
code, a fault in the log, a rocker the machine did not follow, or a temperature that was not reached.

## 5. Adding a step

A step is a function that takes the drill, added to `STEPS` in `drill.py`:

- `d.act(action, text)` tells the owner what to do (`action` is a short name, used by the tests' model of the machine);
- `d.wait(what, until, unless=None, on_esc=WARN)` reads until `until(status)` holds, as long as it takes, and returns
  `"met"` or `"ended"` (`unless` came first); Esc ends the step with `what` recorded as not seen. Give it a `timeout`
  only where the time is the check (the pump stops within 3 s). `d.pause(seconds)` keeps reading;
- `with d.opened(action, text, close_action, close_text):` for something the owner opens and the drill closes again:
  the close prompt comes however the block ends. A step never asks for Enter;
- `d.check(WARN or FAIL, name, ok, detail)` records a verdict; `d.window(since)` gives the statuses read since then.

Then give `FakeClassic` in `test_drill.py` what the step needs and run
`python -m unittest discover -s fork/scripts/bench -p "test_drill.py"`.
