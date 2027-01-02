# Testing

How to test each part of the fork on the PC: the host tests, the display simulator, the BlackPill simulator and the
image comparison; what only the machine can show; and how to re-check the outside evidence the docs rest on. It is for
anyone who changes the firmware, the web UI, the scripts or the docs. Which test a change needs is summed up in
AGENTS.md (Testing); this page is the how-to behind that table, and the pitfalls are in
[troubleshooting.md](troubleshooting.md).

## 1. The tests at a glance

| Part | Test | Where the tests are | CI job |
|---|---|---|---|
| Logic in headers the host can compile: the controller, the J1 link, the module, the bootloader | Host tests (Unity) | `test/fork/`, and upstream's in `test/` | `native` |
| The display firmware and its web API | The display simulator and its black-box tests | `fork/scripts/sim_tests/` | `sim` |
| The web app | `npm run lint:check`, `node --test`, `npm run build` | `web/` | `web` |
| The web app's pages in a browser | Playwright, against a mocked machine | `fork/web-tests/` | `web-browser` |
| The BlackPill: the bootloader, slot A, the safety stops | The BlackPill simulator and its Robot tests | `fork/sim-stm32/tests/` | `stm32-sim`, and the nightly run |
| Firmware that must not change | The image comparison | `fork/scripts/ci/compare_images.sh` | `stock` |
| The fork's scripts | Python `unittest` | a `test_*.py` next to each script | `doc-refs`, for all but one (section 2.4) |
| Upstream's firmware on two real boards, over Bluetooth | [The test bench](../../testbench/README.md) and its scenarios | `fork/testbench/` | none (its simulated machine: `native`) |
| The real hardware | The machine | (section 6) | none |

Say in a report which of these ran. "Host-tested" and "sim-tested" are not "verified on the machine" (AGENTS.md, hard
rule 7). The CI jobs are described in [environment.md](environment.md).

## 2. Host tests

### 2.1 Running them

From Git Bash, with `export PYTHONUTF8=1`:

```bash
python -m platformio test -e native -i test_ota_loadtest     # every suite but the OTA load test
python -m platformio test -e native -f fork/test_zero_cross  # one of the fork's suites
python -m platformio test -e native -f test_button_handler   # one of upstream's
```

On Windows the native env needs `gcc` and `g++` on PATH, from WinLibs, and `test_ota_loadtest` does not build there,
because it needs POSIX sockets ([troubleshooting.md](troubleshooting.md) section 2.4). CI runs every suite on Linux.

### 2.2 How they are built

`env:native` in `platformio.ini` builds each suite for the PC with Unity and no Arduino or ESP-IDF runtime: a test
includes the sources it covers directly, and the env's `-I` list is the union of what the suites need. The suites'
`native_stubs/` folders come before the real headers, so that a suite's stand-in (such as its own `gm_task_watchdog.h`)
wins. Upstream's suites are in `test/`, the fork's in `test/fork/`.

Logic that the fork adds to a header the host can compile gets a suite there. The suites that cover the safety paths are
listed in [faults-and-watchdog.md](../architecture/faults-and-watchdog.md) section 9.1, those of the update path in
[firmware-update.md](../architecture/firmware-update.md) section 11.6.

`test/fork/test_frozen_link` holds the exact bytes that the bootloader on the BlackPill understands over J1. Run it after
every upstream merge, before anything is flashed: a failure means that the merged module may no longer talk to that
bootloader. Do not just update the test's bytes; the choice is in the test's header and in
[firmware-update.md](../architecture/firmware-update.md) section 10.

### 2.3 The OTA load test

`test_ota_loadtest` runs upstream's resumable download against a local server that misbehaves on purpose. It needs POSIX
sockets and the variable `OTA_CHAOS_URL`, and skips its socket tests when the variable is not set. CI starts the server
and runs every suite:

```bash
python3 test/ota_common/chaos_server.py --port 8765 --seed 1 &
OTA_CHAOS_URL=http://127.0.0.1:8765 OTA_LOAD_ITERATIONS=60 python3 -m platformio test -e native
```

`scripts/ota_testbench.sh` is upstream's way to run it.

### 2.4 Scripts and the web app

The fork's Python scripts that have host tests keep them next to the script, as `test_*.py`; the header of each says how
to run it, usually `python -m unittest discover -s <folder> -p "test_*.py"`. For `fork/scripts/bench/gm.py`: `python -m
unittest discover -s fork/scripts/bench -p "test_*.py"`, with no machine needed. CI's `doc-refs` job runs the tests of
thirteen: `check_doc_refs.py`, `claude_review.py`, `shard_robot.py`,
`coderabbit_wait.py`, `conflict_guard.py`, `check_wide_ui.py`, `upstream_reviews.py`, `check_upstream_stock.py`,
`prepare_checkout.py`, `gm.py`, `drill.py`, `merge_module_image.py`, and `fork/scripts/build/test_slot_layout.py`, which
holds the Python copies of the slot header layout to the bootloader's `gm_slots_logic.h`. Only the tests of
`setup_ccache.ps1` run on the PC: they skip themselves off Windows.

The web app's checks run in `web/`: `npm ci`, then `npm run lint:check`, `node --test` and `npm run build`.

### 2.5 The web app in a browser

The tests in `fork/web-tests/` build the web UI, open it in Chromium, Firefox and WebKit (as an iPhone), and click through
it. `machine.js` there answers the WebSocket and `/api/` in the machine's place, so they need neither the machine nor a
simulator, and say nothing about the firmware.

```bash
npm --prefix web ci                     # once, and after its lock file changes
cd fork/web-tests
npm ci
npx playwright install chromium         # once per Playwright version
npm test -- --project=chromium          # add -g "<part of a test's name>" for one test
npm test -- --project=chromium --ui     # step through the tests and look at the page
```

- A page that sends a request `machine.js` has no answer for fails its test: add the answer to `handlers`.
- Find elements by their role or label, as a user does, and check what the page sent with `machine.sent('req:...')`.
- A tool that runs the pump calls `testPumpTool` (`pump-tool.js`) in its spec: it tests Stop, refusals, a dropped
  connection and processes the tool did not start.
- When CI's `web-browser` job fails, its artifact `web-browser-report` holds the screenshots and traces:
  `npx playwright show-report <unzipped folder>`.
- Where Playwright cannot download its browsers, `CHROMIUM_PATH=<a Chromium>` makes the `chromium` project use that one.

## 3. The display simulator

`fork/scripts/sim.sh` runs upstream's desktop simulator, `display-sim` ([sim/README.md](../../../sim/README.md)), in
WSL2. It builds the real display firmware from your checkout, with upstream's mock controller
(`sim/comms/MockController.cpp`) in place of the BlackPill, and serves the web UI, the `/api/` endpoints and `/ws` on
`http://127.0.0.1:8080/`. Set it up once with `bash fork/scripts/sim.sh setup` ([environment.md](environment.md)).

The simulator compiles out MQTT and Home Assistant, HomeKit, mDNS, the Wi-Fi watchdogs, BLE scales and firmware OTA, and
stubs the OTA and BLE-scale endpoints. The mock's temperatures and pressures are plausible, not calibrated, and it runs on
the PC's clock.

### 3.1 Running it

From Git Bash:

```bash
bash fork/scripts/sim.sh run --headless   # in the background: build, wait for its turn, run until stopped
bash fork/scripts/sim.sh wait             # returns once this checkout's simulator listens
python fork/scripts/bench/gm.py --host 127.0.0.1:8080 status   # drive it like the machine
bash fork/scripts/sim.sh stop
```

- Exercise the feature over HTTP and the WebSocket as on the live machine, with `gm.py --host 127.0.0.1:8080`, or in a
  browser.
- Use `127.0.0.1`, not `localhost`: Windows tries IPv6 (`::1`) first, and WSL2's NAT forwards only IPv4, so every request
  to `localhost` waits for the IPv6 attempt to fail (L-188).
- Always pass `--headless`, or a window opens on the owner's screen. `run` also takes `--ap` (start without Wi-Fi
  credentials, in the setup wizard), `--sd` (simulate an SD card) and `--ota-offer` (the update check finds an update;
  nothing is downloaded).
- `shot FILE [MS]` builds, renders MS milliseconds (4000 by default) without a window and saves the simulated
  touchscreen. `build` builds only, and first rebuilds the web UI bundle when anything under `web/` is newer than it.
  `webui` rebuilds the bundle now. `reset` deletes this checkout's `sim_data/`.
- The simulator's state (settings, profiles, shot history) is in the checkout's `sim_data/`, which git ignores. The
  firmware is compiled from a copy of the checkout inside WSL that every build overwrites: edit the checkout, never the
  copy.
- `--wide` before the command (`sim.sh --wide shot FILE`) does the same with the wide display's simulator,
  `display-sim-wide`: the same firmware with the 536 × 240 layout from `fork/ui-wide/`
  ([ADR 47](../adr/0047-a-wide-touch-display-replaces-the-module.md)). `--wide test` runs the same tests against it, as
  CI's `sim` job does.
- `--panel` in its place runs `display-sim-wide-panel` (#629): the wide layout with the display's own driver,
  `fork/wide/WideDriver.cpp`, on stand-ins for the panel and the touch chip (`sim/panel/`). The driver's own moves run in
  it: the sheet under the finger, the drinks row, a screen sliding in or out. `POST /sim/panel/record?on=1` keeps every
  picture the panel shows until `on=0`, and `GET /sim/panel/record` returns them, each as its time in ms (4 bytes) and
  every fourth pixel of every fourth row (134 × 60, 16 bits each). `PanelDriverTests` use it and run only there; CI's
  `sim` job runs them. Not in it: the watcher task of the touch, the mouse (touch comes over `/sim/tap` and
  `/api/display/tap` only) and the real panel's speed (a full picture takes 16 ms here). DERIVED from the code, sim-tested
  2026-12-30.

`bash fork/scripts/sim.sh run --headless --ota-offer` sets `GAGGIMATE_SIM_OTA_OFFER=1`:
the simulator's stand-in for `GitHubOTA` then finds an update for both boards and reports the phases of `update()`. It
downloads nothing, so a real download and the module's restart are not covered. `InstallByTagTests` in
`fork/scripts/sim_tests/test_display_sim.py` covers install by tag (`@fork_only`).

### 3.2 One simulator at a time

The simulator of `run` and `shot` listens on port 8080, and those of `test` on free ports, but all three take turns: they
build, then queue for up to 30 minutes (`run --wait SECONDS` changes that; 0 does not wait).

- **Talk to port 8080 only after `wait` has succeeded.** Until then the port may be another checkout's simulator.
- If `wait` fails, test nothing and read `run`'s output. A failed `wait` leaves `run` queued, and it would take the
  simulator later: `wait` again, or `stop` to cancel it.
- `run` refuses while this checkout's own simulator runs or has a run queued, and `wait` would then succeed on that older
  build: `stop` first.
- `status` shows which checkout's simulator runs and which runs are queued.
- `stop` stops this checkout's simulator and cancels its queued runs, and leaves other checkouts' simulators alone.
  `stop --force` stops another checkout's too: never use it on another session's.
- A checkout with an older `sim.sh` neither queues nor spares other checkouts' simulators on `stop`.

### 3.3 The black-box tests

`bash fork/scripts/sim.sh test` (in the background, about 2 minutes) builds, waits for its turn, and runs the tests in
`fork/scripts/sim_tests/`; it exits non-zero if one fails, and then keeps the folder with that simulator's `sim.log`.
After `--` it passes `-k PATTERN`, `-v`, `-f`, `--jobs N` and `--real-clock` on to the test runner (`run_suite.py`). CI's
`sim` job runs the same tests.

- Each test class and each `boot_*.py` file gets a simulator of its own, on an empty state in a temporary folder (not the
  checkout's `sim_data/`). One runs per CPU at a time, each on a free port.
- Their clocks are mocked: the simulator's time stands still until a test waits, and then moves by exactly that wait. In a
  test, `import simtime as time`: `time.sleep(1)` lets the simulator run a second, in a few milliseconds of the PC's. A
  loop that neither waits nor calls `self.m` never ends.
- The simulator's time of day starts at 10:08 UTC on 2026-01-05.
- With `--upstream` one simulator runs at a time, on the PC's clock: upstream's has neither setting. `--real-clock` puts
  the fork's simulators on the PC's clock too, still one per CPU.

The tests talk to the simulator as the web UI and `gm.py` talk to the module, over HTTP and `/ws`. The machine
behind it is a mock, so they check what happens and ranges, never exact readings. There are two kinds:

- **Upstream's behaviour**, the default: it must hold on upstream's firmware and on the fork's alike.
- **The fork's features**, marked `@fork_only`: skipped when the target is upstream.

`bash fork/scripts/sim.sh test --upstream [REF]` runs the same tests against upstream's firmware at REF (by default the
merge base with `upstream/master`), built with this checkout's web UI bundle. A test that fails on the fork but passes
there is a regression the fork brought in. A display feature that the simulator can reach gets a test here, marked
`@fork_only`.

A test reads the screen and presses it through the calls the real wide display has too
([remote-screen.md](../architecture/remote-screen.md)), with `gm.py`'s helpers: `screen_capture()` for the texts and the
picture of one frame, `screen_find()` and `screen_wait_text()` for a text that shows, `screen_press_point()` for the button
a text names, `screen_tap()` for a tap or a swipe, `screen_record()` for the objects of each frame drawn during an action, without the frames that changed none of them (up to 64 frames or 512 KB, then it stops). Prefer a text to a pixel or a fixed point: `RemoteScreenTests` shows how.

### 3.4 When the simulator does not build

If the simulator does not build with your change, fix it inside `sim/` or behind `GAGGIMATE_SIM`, never in the stock
envs (AGENTS.md, hard rule 3).

## 4. The BlackPill simulator

The real bootloader (`env:stm32-bootloader`) and the real slot A image (`env:controller-stm32-blackpill-a`) boot on a
simulated STM32F411 in Renode 1.17.1, unchanged but for two waits in which the simulated CPU sleeps. Models stand in for the flash, the reset flags, the watchdog, the DMA, the
clocks and the timers, for the two sensors, and for the machine around the board: a plant with the mains zero-cross, the
boiler and the pump circuit. A stand-in for the module's protocol side keeps J1 up and sends commands. How it works, its
models, the monitor commands and its known gaps: [fork/sim-stm32/README.md](../../sim-stm32/README.md).

### 4.1 Running the tests

From Git Bash (WSL2 with Ubuntu, as for the display simulator):

```bash
bash fork/scripts/sim.sh stm32 test --jobs 8         # every file, 8 at once, without the slow tests (about 7 minutes)
bash fork/scripts/sim.sh stm32 test --slow --jobs 8  # with the slow tests
bash fork/scripts/sim.sh stm32 test fork/sim-stm32/tests/flash.robot   # one file, whole, slow tests included
```

- `stm32 test` builds both images and the test-fault image of slot A (`env:controller-stm32-blackpill-faulttest-a`, into `.pio/build-faulttest`, for the fault tests),
  then runs the Robot files in `fork/sim-stm32/tests/` with `renode-test`, longest first by `tests/weights.txt`. It exits
  non-zero if a test fails. `--no-build` skips the build; `--jobs` defaults to one file at a time.
- Tests tagged `slow` need minutes of virtual time and guard something no other test covers; at present that is
  `boiler_hold.robot`. Add `--slow` when you change heater or temperature control. The nightly CI run and the checks
  before a release run them too.
- While it runs it prints a heartbeat every `GM_STM32_HEARTBEAT` seconds (60 by default): the files running, their CPU
  time and the newest output. With `GM_STM32_TEST_LIMIT=SECONDS` it stops the tests after that long, names the files
  still running and exits 124.
- Results go to a folder under `~/.cache/gm-sim/<checkout>/stm32-tests/` inside WSL (`latest` links to the newest); the
  script prints it as Windows sees it.
- The first run installs Renode and the venv for its tests (`stm32 setup` does only that).

To watch the controller rather than test it, `stm32 run` boots both images and prints the controller log:
`stm32 run --for 30` for 30 s of virtual time, `--heat 93` with the module stand-in heating the boiler to 93 C,
`--monitor PORT` with Renode's monitor on a telnet port. One `stm32 run` runs at a time; it does not conflict with the
display simulator. `stm32 status` lists every Renode that runs, test runs included. Both commands first load the set-up in
Renode once and stop with its message if it does not load (a C# model that does not compile, say).

The tests count their timeouts in virtual time, so their results do not depend on the PC's load; only their speed does.

### 4.2 Where the images are built

For a checkout on the Windows disk, `sim.sh` builds the images with Windows PlatformIO through Git Bash, so they carry the
checkout's real version. On plain Linux, such as a CI runner, or for a checkout on WSL's own disk, it builds them with that
machine's PlatformIO: the venv `~/.venvs/pio` that `sim.sh setup` made, else `python3 -m platformio`. Such a build is
stamped `v0.0.0-g<sha>` from that machine's git. The `stm32` commands run on plain Linux; the display simulator's still
need WSL and Windows.

### 4.3 In CI

The `stm32-sim` job runs the tests without the slow ones whenever something the bootloader, slot A or the simulator are
made from has changed (`fork/scripts/ci/changes.sh`, output `stm32sim`), and `ci-gate` fails with it. It runs in two
shards on two runners, which split the files by `tests/weights.txt` (`fork/scripts/ci/shard_robot.py`), and uploads the
build logs and Robot results when it fails. `fork-sim-nightly.yml` runs the whole suite with the slow tests on `master`
every night when something the simulator is made from changed since the last run that passed, and on demand with
`gh workflow run fork-sim-nightly.yml -R pvyleta/gaggimate`. A slower runner makes the suites slower, not wrong. The jobs,
their limits and their timings are in [environment.md](environment.md); why CI runs them is
[ADR 25](../adr/0025-ci-runs-the-blackpill-sim-robot.md).

### 4.4 What it covers

Which safety path each file tests, and what stays with the machine, is in the README's "Safety paths" table, and per file
in [faults-and-watchdog.md](../architecture/faults-and-watchdog.md) section 9.2. The simulator does not reach the module's
own code (the stand-in replaces it), USB, real sensors, or the timing of the real J1 link. The plant's numbers are
plausible, not calibrated.

Pitfalls when writing a test, such as reading firmware state after a pause of the log tester, are in
[troubleshooting.md](troubleshooting.md) section 4.

## 5. Comparing images

`bash fork/scripts/ci/compare_images.sh <base-ref> [env...]` (Git Bash) shows whether a change alters the firmware images.
It builds the base and then the head (`HEAD`, or `GM_COMPARE_HEAD`) one after the other in the same temporary worktree,
with the same version stamp (`v0.0.0-gcompare`) and build time (the base commit's, as `SOURCE_DATE_EPOCH`), because a
build's paths, stamp and time end up in its image. It builds committed code only and warns about uncommitted changes.

- Without envs it compares the stock `controller`, `controller-stm32-blackpill`, its two slot builds and
  `stm32-bootloader`.
- Exit status 0: every image is identical; 1: at least one differs; 2: no comparison could be made.
- "Identical" allows one difference (`fork/scripts/ci/image_diff.py`): an ESP32 application image carries the SHA-256 of
  its ELF file, whose debug information changes when source lines move, so images that differ only there, and in the
  checksum and digest that follow from it, count as identical, and the report says so.
- The work folder is `$TMPDIR/gm-compare` (or `GM_COMPARE_DIR`); the images and build logs stay in its `out/`. It takes
  several minutes.
- Commits up to `11ea0ef` (2026-12-30) may ask for SensorLib 0.2.3, which PlatformIO's registry no longer has. To compare
  two of them, run the script from a worktree of `11ea0ef`: it takes that version from Git.

The stock `controller` must stay identical to the pull request's base (AGENTS.md, hard rule 3). CI's `stock` job runs
`compare_images.sh <base> controller` and fails on a difference unless the pull request carries the label
`stock-binary-changed`. Use it on the PC as well for a change that should not alter the STM32 images, such as a cleanup.

## 6. What only the machine can show

A simulator run is enough for a change to the display firmware's logic or the web UI that the simulator builds; report
it as "sim-tested". The machine is still needed for:

- anything running on the BlackPill, beyond what its simulator shows;
- the J1 link and its timing: the display simulator runs the real transport only against its own stand-in controller
  (`sim/comms/SimJ1.h`), for the remote log and the controller update, and the BlackPill simulator's stand-in is not the
  module's code;
- pins and drivers (`src/display/drivers/`);
- Wi-Fi, mDNS, MQTT, HomeKit, BLE scales and OTA;
- real temperatures and pressures: neither the mock nor the plant is calibrated.

The safety paths (the boiler temperature cut-offs, the 20 s link-loss stop, the pump gate's zero-cross watchdog, the
fail-safe and the task watchdog) are verified only on the machine, whatever the simulators show.

Put a build on the machine yourself when it needs a check there: publish it as a test build and install it with `python
fork/scripts/bench/gm.py update <tag>`, without asking (AGENTS.md, hard rule 5). Read the machine with `gm.py`, the wide
display's screen with `gm.py display` ([remote-screen.md](../architecture/remote-screen.md)), and the controller's log
over Wi-Fi with `fork/scripts/bench/remote_log.py` ([fork/scripts/bench/README.md](../../scripts/bench/README.md)). Ask
the owner only for what needs hands or eyes at the machine.

## 7. Re-checking the evidence

The hardware docs rest on outside sources read at pinned commits. The repositories, their short names (`gm`, `ch`,
`gg-legacy`, `gg-main`, `gg-docs`) and their full commits are in [sources.md](../hardware/sources.md) section 1; a doc that
cites `gg-legacy:src/pindef.h` means that file at that commit. The repositories' default branches differ: `master` for
GaggiMate, `main` for Gaggiuino (whose STM32 source is on `release/stm32-blackpill`), `HEAD` for CoffeeHat.

Run the commands below in a scratch folder outside the repository. They were checked on 2026-12-10: every URL answered,
and the script listed the nets on U1.

### 7.1 The V3 schematic and its README

```bash
SHA=47d08f2ea9fd151b9f994b2859b9594ec646e6f3   # ch
B=https://raw.githubusercontent.com/banoz/CoffeeHat/$SHA/Hardware/GaggiaBoard_V3
curl -sL -o GaggiaBoard_V3.sch $B/EAGLE/GaggiaBoard_V3.sch
curl -sL -o README_v3.md       $B/README.md
```

The `.sch` file is Eagle XML. This lists the nets that touch the BlackPill (part U1), with every pin on each:

```python
import sys, xml.etree.ElementTree as ET
sys.stdout.reconfigure(encoding="utf-8")   # the Windows console is cp1252 otherwise
root = ET.parse("GaggiaBoard_V3.sch").getroot()
nets = {}
for sheet in root.findall("drawing/schematic/sheets/sheet"):
    for net in sheet.findall("nets/net"):
        for seg in net.findall("segment"):
            for pr in seg.findall("pinref"):
                nets.setdefault(net.get("name"), set()).add((pr.get("part"), pr.get("pin")))
for name, pins in sorted(nets.items()):
    if any(p[0] == "U1" for p in pins):
        print(name, sorted(pins))
```

### 7.2 The legacy Gaggiuino firmware

The pins, the pressure ADC's class and the zero-cross edge of the firmware the board was designed to run:

```bash
SHA=bddc57a63552b921a9f54024e41bc04965fa8dd8   # gg-legacy
B=https://raw.githubusercontent.com/Zer0-bit/gaggiuino/$SHA
curl -sL $B/src/pindef.h
curl -sL $B/src/peripherals/pressure_sensor.cpp | head -20
curl -sL $B/src/peripherals/pump.h | grep -n ZC_MODE
```

### 7.3 GaggiMate and the STM32 core

GaggiMate's facts are read in this checkout, not at the pin, since the fork has merged upstream past it: see the files and
functions that [gaggimate.md](../architecture/gaggimate.md) names. The BlackPill's clock facts (L-139,
[stm32-port.md](../architecture/stm32-port.md) section 3.3) come from the STM32 core that `ststm32@20.1.0` installs, the
version pinned in `fork/platformio.ini`, under
`%USERPROFILE%\.platformio\packages\framework-arduinoststm32\variants\STM32F4xx\F411C(C-E)(U-Y)\`.
