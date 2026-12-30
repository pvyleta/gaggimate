# Bench tools

## gm.py: the live machine over Wi-Fi

`gm.py` reads and drives the machine through the headless module, the same way the web UI does: HTTP for settings,
shot files and the controller log, and the WebSocket `/ws` for status, profiles, modes and processes. Use it instead
of writing curl calls or a WebSocket client in a session. It needs `python -m pip install --user websocket-client`
(installed on the owner's PC). The host is `gaggimate.local`, or `$GM_HOST`, or `--host`; `--host 127.0.0.1:8080`
reaches the display simulator (AGENTS.md, Testing). Output is JSON unless a
command says otherwise. Exit status: 0 done, 1 refused or condition not met, 2 machine not reachable.

```bash
G="python fork/scripts/bench/gm.py"
$G status                              # mode, state, temperatures, pressure, flow, process, warnings (--all, --raw)
$G watch --seconds 300 --jsonl "$TEMP/soak.jsonl"   # one line a second; every snapshot kept in the file
$G wait "temp>=92" "state==ready" --timeout 900 -v  # exit 0 when all hold, 1 on timeout
$G profiles                            # id, label, utility, selected; `profile show <id>` for one in full
$G shots --limit 5                     # recent shots; `shot <id>` gives phases and min/avg/max, --csv FILE the samples
$G settings targetSteamTemp pid        # passwords redacted; --show-secrets only when a task needs one
$G log --tail 50                       # controller log (GM_REMOTE_LOG builds); `console S` prints the status dump
$G log --display --all                 # the display's own log, also from before a restart or a power-off
```

Commands that change the machine:

```bash
$G mode brew                           # standby | brew | steam | water | grind; waits until the mode shows
$G brew start --profile <id>           # selects, switches to brew, starts, follows, prints the saved shot id
$G brew start --max-seconds 30         # stops it after 30 s (default 120; 0 = let the profile run on)
$G brew stop
$G flush start                         # flush stop ends a hold-to-flush; brew stop ends any process
$G temp up --steps 2                   # target of the current mode, 1 C a step
$G set targetSteamTemp=145             # any /api/settings field; prints before and after
$G set wifiPassword=@/path/outside/repo/pw.txt   # KEY=@file keeps a secret off the command line
$G profile save my-profile.json        # also select, delete, favorite, unfavorite
$G autotune --wattage <heater W>       # PID autotune; heats the boiler for minutes
$G http GET api/machine-profiles       # any other HTTP call; `ws '{"tp": "req:..."}' --reply` for the WebSocket
$G update                              # both boards' versions; changes nothing
$G update v1.10.0-g1a2b3c4             # install that release or test build over Wi-Fi (fork/docs/runbooks/releasing.md section 7.2)
$G update --latest                     # the module's own Update: the latest release, if newer
```

The wide display's screen ([remote-screen.md](../../docs/architecture/remote-screen.md)), also in the simulator:

```bash
$G display info                        # the build that runs, its slot and its image's hash
$G display info --image .pio/build/display-wide-191/firmware.bin   # exit 0 only if the display runs exactly this image
$G display ui                          # the texts that show, with where they are (--all: every object)
$G display screenshot "$TEMP/screen.png"   # the picture, and the texts of the same frame (.png needs Pillow, .bmp nothing)
$G display wait "Flush" --timeout 5    # exit 0 when the text shows; --gone when it no longer does
$G display record --seconds 3 --tap-text Water   # the texts of every frame drawn: a screen that flashes by is in the list
$G display tap --text Espresso         # bench build (display-wide-191-touch): presses the button the text names
$G display tap 469 104                 # or a point
$G display swipe 268 40 268 220        # from x y to x y; --ms for a slower one
```

`display tap`, `display swipe` and `display record --tap-text` change the machine: they press what a finger would.

Rules (AGENTS.md, Working with the owner):

- Reading is fine at any time. Commands that change the machine run only when the owner asked for them in this
  session. Those that run the pump or the heater (`mode brew|steam|water`, `brew`, `flush`, `autotune`) also need the
  owner to have set the machine up: water in the tank, a portafilter and cup for a brew, the drip tray in place.
- `update` is the exception: agents run it without asking (AGENTS.md hard rule 5), once
  `python fork/scripts/dev/install_needs_owner.py <module> <controller> <new tag>` exits 0, with the `module` and
  `controller` values that `update` with no tag prints; exit 1 or 2 means the build changes what switches the heater, pump or valve, or that it cannot tell, and the install waits for the owner's yes. It refuses while a process runs,
  installs in Standby, holds it there past the new controller image's 60 s trial window, checks both versions again and
  puts the machine back in Standby or Brew (steam, water and grind come back as Brew), but only while the Standby it
  set is still the one in force (T-68). It hears every status the module sends. It undoes the module's startup mode
  (Brew) once, after the restart, because the controller updates only in Standby. Any other mode change it did not ask
  for (someone chose Brew, Steam or Standby, an auto-wakeup, the standby timeout) ends its hold for good: it sends no
  more Standby, restores nothing and says why on stderr. It also restores nothing when the module never applied its
  startup mode, since a person's Standby makes the module drop that switch. If it fails after the module restarted, it
  leaves the machine in Standby, or as it was found if someone changed it. This is best effort: if it loses the module,
  the module can apply its startup mode (Brew) on its own. **Limit:** a Standby chosen while the machine already shows
  Standby changes nothing the module reports, so `update` cannot see it and still restores Brew. Closing that needs the
  module to report who changed the mode, or `update` never switching Brew on (card T-68).
- `brew start`'s limit (`--max-seconds`, 120 s unless told otherwise) is gm.py's, on the PC. The module keeps a brew
  running when gm.py's connection drops, so with `--no-follow`, or if the PC sleeps or gm.py ends first, the
  profile's own end is the limit.
- gm.py does what the web UI does, plus installing a release by its tag. The firmware's safety stops (thermal runaway,
  the 20 s link-loss stop, the brew safety timeout) stay in charge. Flashing over a cable stays with PlatformIO
  (AGENTS.md, Commands).
- `mode` and `brew start` refuse unless the module reports the machine ready. `brew start` cancels a warning
  confirmation (for example low water) unless given `--ignore-warnings`.
- Passwords: `settings` and `set` redact them unless `--show-secrets`. Never copy one into the repo or a reply.
- In Git Bash, write `http` paths without the leading slash (`api/status`): Git Bash turns `/api/status` into a
  Windows path, which gm.py refuses.
- Reading the numbers: `temp` already has the `temperatureOffset` setting subtracted, so it is lower than what the
  controller's own log reports. In standby with no autotune running, `heater_power` keeps the last value the PID
  computed while the heater is off (`Heater.cpp`, `setpoint <= 0` turns the output off without clearing that value).
  An autotune also runs in standby and does heat: `state` then reads `autotuning`, and `heater_power` is real.
- Host tests: `python -m unittest discover -s fork/scripts/bench -p "test_*.py"` (no machine needed). Checked against
  the machine on 2026-12-08: every reading command, and a shot decoded the same as the web UI's parser.

## drill.py: the machine drill, done by hand

A guided check the owner runs at the machine with no coffee: the drill says which rocker to flip or knob to open, reads
the machine live over Wi-Fi, checks what it did and says when to stop; `--check` alone reads the error code, the
controller log and the last shots after days of use. It sends no mode, brew or flush command; it only deletes the
blind shots it made, unless `--keep-shots`. The owner's side, the steps and how to
add one: [machine-drill.md](../../docs/runbooks/machine-drill.md). Host tests:
`python -m unittest discover -s fork/scripts/bench -p "test_drill.py"`, against a small model of the machine.

## The other tools

Small tools from the first bench sessions (T-12, T-13, T-20, 2026-12-06), for an agent on the owner's Windows PC with
the machine on the bench. Python needs `pyserial` (PlatformIO brings it). OpenOCD comes with PlatformIO as
`%USERPROFILE%\.platformio\packages\tool-openocd` after the first ST-Link upload.

| Tool | What it does |
|---|---|
| `stm32_log.py <log>` | Reads the controller's USB log (BlackPill USB-C, VID 0483 PID 5740) into a file, holds DTR so the controller logs, reopens after every reset or reflash, and sends whatever is written to `<log>.cmd` (`S` = status dump). Keep it running for the whole session. |
| `remote_log.py <log> [host]` | SQ-03: the same over Wi-Fi, through the module (`gaggimate.local` by default), with no cable: polls `/api/controller/log` and posts what is written to `<log>.cmd` to `/api/controller/console`. Lines starting `[module]` come from the module (link up and down, missing frames). Needs both boards built with `-DGM_REMOTE_LOG` (on the owner's machine since 2026-12-07, L-167); stdlib only. Keeps reading across a module restart. The first choice for log checks: no cable at the machine. If J1 or the module is down there is nothing to read: use `stm32_log.py`. |
| `display_log_usb.py <port> <file>` | Fetches the display's own log over its USB port, also from before the last restart or power-off, for when its Wi-Fi does not work ([display-log.md](../../docs/architecture/display-log.md)). Over Wi-Fi: `gm.py log --display --all`. |
| `esp_log.py <port> <log> [--no-reset]` | Reads the headless module's CH343 port (its log, `ESP_LOG` included, is on UART0 at 115200). Without `--no-reset` it reboots the module once so a first boot's Wi-Fi password is captured. `reset <s>` written to `<log>.cmd` holds the module in reset for `<s>` seconds while the reader keeps the port. |
| `esp_hold_reset.py <port> <s>` | Holds the module in reset for `<s>` seconds, then lets it boot: a link loss without touching J1. |
| `wait_log.py <log> <from_line> <regex> <timeout_s>` | Waits for a line in a log after a given line count, then prints what arrived. |
| `outputs_poll.tcl` | OpenOCD script: prints every change of the four load outputs (heater PA15, SSR2 PA8, pump PA1, valve PC13) over SWD for 45 s without halting the core; `-c "set RESET_FIRST 1"` restarts the controller first, `-c "set DURATION_S 300"` watches longer. |
| `slots_read.py` | SQ-02: reads the bootloader's version, both slot headers (sequence, MD5, version, confirmed, rejected, boot words, activation pairs) and BKP17R to BKP19R over SWD, decoded, without halting the core. |
| `reset_during_erase.tcl` | SQ-02: OpenOCD script that waits until the chip erases flash sector `SECTOR` (`-c "set SECTOR 6"`) and resets it 200 ms into that erase with SYSRESETREQ: a stand-in for a power cut during an erase, which a hand cannot time. |

Windows opens a COM port for one program at a time: stop a reader before flashing over that port or holding it in
reset, and send controller commands through `<log>.cmd`. The ST-Link is shared the same way: no two OpenOCD sessions
at once, and none during a PlatformIO upload.

Examples (Git Bash, repo root):

```bash
python -u fork/scripts/bench/stm32_log.py "$TEMP/t14-controller.log" &      # controller log, keep running
python -u fork/scripts/bench/remote_log.py "$TEMP/t14-controller.log" &      # or the same over Wi-Fi (SQ-03), no USB-C cable
printf S > "$TEMP/t14-controller.log.cmd"                             # status dump into that log
OCD="$USERPROFILE/.platformio/packages/tool-openocd"
"$OCD/bin/openocd.exe" -s "$OCD/openocd/scripts" -f interface/stlink.cfg -c "transport select swd" \
  -f target/stm32f4x.cfg -c "set RESET_FIRST 0" -f "$(cygpath -m fork/scripts/bench/outputs_poll.tcl)"
```

Logs are working files: keep them outside the repo, and copy only the findings into the issue and, if they last, `fork/docs/lab-notebook/`.
