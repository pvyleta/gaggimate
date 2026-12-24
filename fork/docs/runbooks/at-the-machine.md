# Working at the machine

How to do a check on the owner's machine, which runs GaggiMate on both boards in daily use, on mains. It says what to
try over Wi-Fi first, what to connect and unplug for a flash over the ST-Link or over the module's USB, how to read the
logs, and the mains rules that apply throughout. It is for the agent who needs the machine and for the owner, who does
the hands-on part. What the machine and its boards are: [modded-classic.md](../hardware/modded-classic.md),
[gaggiuino-v3-board.md](../hardware/gaggiuino-v3-board.md) and [module.md](../hardware/module.md).

## 1. Wi-Fi first

The module is on the home Wi-Fi at `gaggimate.local`, and both boards run builds with the remote log (`GM_REMOTE_LOG` is
set in `display-headless-n16r8` and `controller-stm32-blackpill`, so in every release and test build). Most checks need
no cable and nobody at the machine:

- `python fork/scripts/bench/gm.py` reads the status, waits on a condition, lists shots, profiles and settings, and
  prints the controller's log; `gm.py update` alone shows what both boards run
  ([the bench README](../../scripts/bench/README.md)).
- `python -u fork/scripts/bench/remote_log.py <file outside the repo>` keeps the controller's log in a file for a whole
  session ([remote-log.md](../architecture/remote-log.md)).
- A new build reaches both boards over Wi-Fi: `gm.py update <tag>` installs a release or a test build, and the module
  brings the BlackPill along at its next start. Who may install what, and when the owner must say yes first: AGENTS.md
  hard rule 5 and [releasing.md](releasing.md).

Reading is fine at any time. A command that changes the machine (`mode`, `brew`, `flush`, `temp`, `autotune`, `set`,
changes to profiles and shots) runs only when the owner asked for it in this session. One that runs the pump or the
heater also needs the owner to have set the machine up: water in the tank, a portafilter and cup for a brew, the drip
tray in place. [gaggia-classic.md](../hardware/gaggia-classic.md) has the exact steps for water, steam and the rockers.
The module puts the machine in Standby after 15 minutes idle, so a test that waits for the owner should say so first.

A cable or a person is needed only for:

- the log when J1 or the module is down, and the module's own log (section 6);
- the BlackPill's bootloader and slot headers, and its outputs read over SWD (section 4);
- a module that does not boot or does not join Wi-Fi after an update and has not gone back to its previous image by
  itself (builds with the rollback of [ADR 39](../adr/0039-a-new-module-image-is-kept-only-once-healthy.md) do within 3
  minutes, older ones keep a new image at once): it needs USB (section 5);
- what needs eyes or hands: the lamps, the knob, water in the cup.

Ask the owner only for those. Every hands-on step says up front what to connect where and what to unplug; if nothing
needs connecting, say that.

## 2. The mains rules

The rules are in [mains-test-rules.md](../safety/mains-test-rules.md) and AGENTS.md hard rule 1. At the machine they
come to this:

- **Cable work is done off mains.** Flashing over a cable (the ST-Link or the module's USB) and bring-up happen with the
  machine unplugged at the wall. Updating the module over Wi-Fi is the exception: it may run on mains, from the fork's
  releases and test builds, with no process running.
- **J1 stays connected.** The owner keeps its four wires on the module's pins, also while the module is flashed over USB
  with the machine unplugged. That has been done on the machine with no harm (BENCH, L-167, L-171).
- **Before mains goes back on, unplug the module's USB-C and the ST-Link.** Whether the module's USB 5 V reaches its 5Vin
  pin, and through J1 the board's 5 V rail, is not recorded (UNVERIFIED, [module.md](../hardware/module.md) section 4).
  The ST-Link's 3.3 V would meet the board's own 3.3 V rail.
- **The BlackPill's USB-C may stay on the PC on mains,** for its log. The board's supply, PSU1, is an isolated module
  rated for 3 kVAC from input to output, so the low-voltage side is isolated from mains (DERIVED,
  [gaggiuino-v3-board.md](../hardware/gaggiuino-v3-board.md) section 4.2). A laptop on battery adds margin.
- **Never touch the board while it is powered from mains.** Probing it on mains needs an isolation transformer, an RCD,
  an insulated work area and a second person aware.
- **Safety paths need the full set-up.** A test on mains of a safety path (the boiler temperature cut-offs, the 20 s
  link-loss stop, the pump gate's zero-cross watchdog, the STM32 fail-safe, the task watchdog), and the install of a
  build that changes one, need the set-up of the mains rules first. Never run or suggest one without it. The heater-rise
  check is on ([ADR 43](../adr/0043-the-heater-rise-check-is-on.md)): do not turn it off.
- **No hardware or cable changes.** Unplugging and replugging a connector for a test, or lifting the BlackPill out of its
  socket, is fine. Neither is needed to flash: the ST-Link is wired to the BlackPill in its socket.

## 3. What plugs in where

| Cable | Where it goes | What it is for | On mains |
|---|---|---|---|
| J1 | The Gaggiuino board's J1 to the module's 5Vin, GPIO17, GPIO18 and GND (four loose wires at the module) | The link between the boards, and the module's power | Always connected |
| The module's USB-C | The port with the CH343 USB-serial chip, to the PC (COM3 on the owner's PC) or to a charger | Flashing the module, its own log at 115200 baud, or power while the machine is unplugged | Unplugged |
| The BlackPill's USB-C | Straight into the PC, not through a hub (COM4 on the owner's PC) | The controller's USB log | May stay |
| The ST-Link | A V2 clone wired to the BlackPill's SWD pins (PA13, PA14, ground and 3.3 V); its USB to the PC | Flashing the bootloader and the slots, reading them and the outputs over SWD | Unplugged |

- With the BlackPill's USB-C and the ST-Link both plugged in, take the ST-Link's 3.3 V wire off.
- Plug the BlackPill's USB-C straight into the PC: behind a hub, Windows once failed to see it again after a watchdog
  reset until it was replugged (L-155).
- With the machine unplugged, the board runs from the BlackPill's USB-C or from the ST-Link; which of them fed the 5 V
  rail was not established ([gaggiuino-v3-board.md](../hardware/gaggiuino-v3-board.md) section 4.1).
- Windows needs the WinUSB driver on the ST-Link, and the module's port needs no extra driver
  ([environment.md](../development/environment.md)).
- A COM port and the ST-Link serve one program at a time. Stop a log reader before flashing or resetting through its
  port, and never run two OpenOCD sessions, or OpenOCD during a PlatformIO upload.

## 4. Flashing the BlackPill over the ST-Link

A new controller normally reaches the BlackPill through the module. The ST-Link is for the bootloader, for recovery, and
for checks that only SWD reaches ([the sheet of #219](https://github.com/pvyleta/gaggimate/blob/af00354380dc69c1cce3a35434cf4e38e47eb52e/fork/docs/lab-notebook/st-link-sitting-2026-12-11.md) is the record of
one such sitting). It is used only when the owner asks (AGENTS.md hard rule 5).

### 4.1 Connect

1. The machine is off and unplugged at the wall.
2. The ST-Link's USB goes into the PC. The BlackPill stays in its socket.
3. The module's USB-C goes to the PC or a charger, so that the module runs. J1 stays connected.
4. For the controller's log, the BlackPill's USB-C goes straight into the PC; then take the ST-Link's 3.3 V wire off.

### 4.2 Flash

```bash
python -m platformio run -e stm32-bootloader -t upload
python -m platformio run -e controller-stm32-blackpill-a -t upload
```

- The first command writes the bootloader to sector 0 only. It then starts whatever valid slot the board already holds;
  on a board with none it waits with the outputs off until the second command.
- The second writes slot A (sequence 1) and erases the first sector of slot B, so it also drops the fallback build.
- `python -m platformio run -e controller-stm32-blackpill -t upload` writes the controller without the bootloader at
  `0x08000000`, which removes the bootloader. It is the way back, not the daily path.
- Without a build: each release carries `controller-stm32-blackpill-bootloader.bin` (for `0x08000000`) and
  `controller-stm32-blackpill-slot-a.bin` (for `0x08004000`, with sector 6 erased as well) ([releasing.md](releasing.md)).

The layout and the bootloader: [firmware-update.md](../architecture/firmware-update.md) sections 3 and 11.5.

### 4.3 Check it, and what the module does next

- `python fork/scripts/bench/slots_read.py` reads the bootloader's version and both slot headers over SWD, and
  `outputs_poll.tcl` prints every change of the four load outputs, both without halting the core
  ([the bench README](../../scripts/bench/README.md)).
- At each of its starts the module checks the BlackPill, and brings it to the module's own build (by sending it, or by
  switching to a slot that already holds it) unless the running slot holds exactly that image
  ([firmware-update.md](../architecture/firmware-update.md) section 8.1). So a controller flashed
  over the ST-Link stays only until the module's next start, unless it is the build the module carries (DERIVED). A
  controller build meant to stay goes onto the machine inside a module build.

## 5. Flashing the module over USB

Over Wi-Fi is the normal way. USB is for a module that does not boot or does not join Wi-Fi, or when the owner asks.

### 5.1 Connect

1. The machine is off and unplugged at the wall.
2. The module's USB-C, the port with the CH343 chip, goes into the PC. J1 stays connected.
3. Nothing else is needed. Stop `esp_log.py` if it holds the port.

### 5.2 Build and flash

```bash
bash scripts/build_webui.sh
bash fork/scripts/build/build_controller_images.sh
python -m platformio run -e display-headless-n16r8 -t upload --upload-port COM3
```

- Run all three from the same clean commit: the module's build stops if the controller images carry another version
  stamp. Without `build_webui.sh` the module serves an empty web UI; without `build_controller_images.sh` it carries no
  controller. `fork/scripts/release/release_fork.sh --dry-run --build --ignore-tag-state <any tag>` makes the same build
  and checks it ([releasing.md](releasing.md)).
- Always pass `--upload-port`, or PlatformIO may pick the BlackPill's port.
- PlatformIO's esptool needs Python packages that it does not bring along
  ([troubleshooting.md](../development/troubleshooting.md)).
- No filesystem image is needed: the module formats LittleFS at its first mount, and the web UI is inside the app image
  ([module.md](../hardware/module.md) section 5.1).

### 5.3 After the flash

1. Unplug the module's USB-C before mains goes back on. J1 stays connected.
2. At its next start the module brings the BlackPill to the controller build it carries. It keeps the machine in Standby
   until that check has decided, for at most 60 s, and only then applies the startup mode (Brew on the owner's machine)
   ([firmware-update.md](../architecture/firmware-update.md) section 8.3).
3. `gm.py update` shows what both boards run.

## 6. Reading the logs

Try them in this order.

1. **Over Wi-Fi.** `gm.py log --tail 50` prints the controller's log, and `gm.py console S` sends the status dump and
   prints what follows. `remote_log.py` keeps it in a file and sends what is written to `<file>.cmd`. The stream holds the
   controller's lines, its `[boot]` report each time the module subscribes, and the module's own `[module]` lines (link
   up and down, `controller update:`). It needs J1 up; while the BlackPill runs its bootloader nothing comes, and the
   module's 32 KB copy is lost when it restarts ([remote-log.md](../architecture/remote-log.md) section 4).
2. **The BlackPill's USB-C**, when J1 or the module is down: `python -u fork/scripts/bench/stm32_log.py <file>`. The
   controller writes to the port only while a host holds DTR, which the reader does; it reopens after every reset or
   flash and sends what is written to `<file>.cmd`. Each boot waits 5 s before the controller sets up its hardware
   (`delay(5000)` in `GaggiMateController::setup()`), and the `[boot]` report comes once the port is open.
3. **The module's USB-C**, for the module's own log: `python fork/scripts/bench/esp_log.py COM3 <file>` (115200 baud,
   `ESP_LOG` included). Without `--no-reset` it restarts the module once, so that the boot is captured. Neither reader
   is a way to restart a board: power-cycle it ([module.md](../hardware/module.md) section 5.2).

The `[boot]` report names the reset's cause and, after a stop, the stop's reason
([faults-and-watchdog.md](../architecture/faults-and-watchdog.md) section 5). Logs are working files: keep them outside
the repo. The module's first boot prints its access point's password, and `/api/settings` holds passwords too; never copy
them into the repo or a reply.

## 7. After a session

- Put the machine back for daily use: the module's USB-C and the ST-Link unplugged before mains goes on, J1 connected.
- Say what both boards run now (`gm.py update`), if anything was installed or flashed.
- Record the result in the issue's closing comment: what was done and what was seen, and only what was seen in a log or
  a reading counts as verified on the machine (AGENTS.md hard rule 7). A finding that lasts goes in a dated page of the
  [lab notebook](../lab-notebook/README.md). No passwords or LAN addresses.
- If the owner skipped a step, record the skip and carry on.

Going back to Gaggiuino: [rollback.md](rollback.md).
