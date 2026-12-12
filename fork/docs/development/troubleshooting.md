# Troubleshooting

The known pitfalls of working on the fork, grouped by area: Windows and Git, PlatformIO, the STM32 build, the
simulators, the module and the machine. Each says what you see, why, and what to do. It is for anyone who builds, tests
or flashes the fork; how the PC is set up is in [environment.md](environment.md), and how to run the tests in
[testing.md](testing.md).

## 1. Windows and Git

### 1.1 Python crashes on a character

- **Symptom:** PlatformIO or a Python script stops with a `UnicodeEncodeError` from the `charmap` codec, often on text
  fetched from the web.
- **Cause:** the Windows console is cp1252, and Python writes to it in that encoding unless told otherwise.
- **Fix:** `export PYTHONUTF8=1` in every shell (`$env:PYTHONUTF8 = "1"` in PowerShell); the repository's build scripts
  set it themselves. `python -I` ignores every `PYTHON*` variable, `PYTHONUTF8` and `PYTHONIOENCODING` included: there,
  add `-X utf8`, or call `sys.stdout.reconfigure(encoding="utf-8")` in the script.

### 1.2 Line endings

- **Symptom:** a diff shows whole files changed, or git warns "LF will be replaced by CRLF".
- **Cause:** `core.autocrlf` is `true` on the owner's PC, so many working-tree files are CRLF, while `.editorconfig` asks
  for LF. Git normalises on commit; `.gitattributes` keeps `*.sh` LF, because bash rejects CRLF.
- **Fix:** check your diff for line-ending noise before you commit. A script that edits a file must keep its line endings
  ([environment.md](environment.md), Windows).

### 1.3 `gh` acts on upstream

- **Symptom:** `gh pr`, `gh run` or `gh issue` show or change `jniebuhr/gaggimate` instead of the fork.
- **Cause:** `gh` can pick the upstream repository of a fork as its default.
- **Fix:** always pass `-R pvyleta/gaggimate`.

### 1.4 A clone pulls 955 MB

- **Symptom:** `gh repo fork --clone`, a plain clone or an unshallowing fetch downloads about 955 MB of history.
- **Fix:** use shallow clones; the fork's clone is shallow, so do not unshallow it
  ([git-workflow.md](git-workflow.md)).

### 1.5 An upstream workflow would publish on the fork

- **Symptom:** `fork/scripts/release/release_fork.sh` refuses to run because a workflow that publishes releases is active
  on the fork; or, after an upstream merge, a workflow nobody expected runs on every push.
- **Cause:** GitHub Actions is on for the fork, and every workflow run's log is public. Upstream's `build.yml`,
  `build-nightly.yml` and `pr-flash.yml` are disabled in the repository's settings, not in the files: `build.yml` runs on
  every pushed `v*` tag and `build-nightly.yml` on every push to `master`, and both would publish upstream's images
  under the fork's release names. A new workflow from upstream arrives enabled with the merge that brings it.
- **Fix:** never enable those three. After an upstream merge, check each new workflow, and disable one that publishes:
  `gh workflow disable <file> --repo pvyleta/gaggimate`, the command `release_fork.sh` prints. A pushed `v*` tag, a test
  build's included, starts only upstream's read-only `check.yml` (L-177; `ota-testbench.yml` is disabled too since 2026-12-12). Releasing is in
  [releasing.md](../runbooks/releasing.md).

### 1.6 Other Windows pitfalls

Git Bash rewriting arguments that look like paths (`MSYS_NO_PATHCONV`), the executable bit, the Claude desktop app's
redirected AppData folder and power settings that slow builds are in [environment.md](environment.md) (Windows).

## 2. PlatformIO

### 2.1 `pio` is not found

- **Cause:** PlatformIO is installed in the Microsoft Store Python's user site, whose `Scripts` folder is not on PATH.
- **Fix:** run it as `python -m platformio`, with `PYTHONUTF8=1` (section 1.1).

### 2.2 A build compiles everything again

- **Symptom:** a `pio run` that should take seconds compiles every file, or an image that an earlier run built is gone
  from `.pio/build`.
- **Cause:** PlatformIO keeps a checksum of its own version, of the project's configuration and of the names of the
  `.c`, `.cc`, `.cpp`, `.h`, `.hpp`, `.s` and `.S` files under `src/`, `include/` and `lib/`
  (`compute_project_checksum()` in `platformio/project/helpers.py`). Every run computes it before it builds and, when it
  differs from the one in `.pio/build/project.checksum`, deletes the whole `.pio/build`, every env's output with it
  (`clean_build_dir()` in `platformio/run/helpers.py`; VERIFIED in PlatformIO 6.2.0's source). So a source file added,
  removed or renamed under those folders, a change to `platformio.ini` or `fork/platformio.ini`, or a new PlatformIO
  costs a full build of every env at the next run (DERIVED). Files under `fork/` are outside those folders and do not
  count. In a new checkout, the first build's own `pre:` scripts create such files after the checksum is taken:
  `src/version.h` (`scripts/auto_firmware_version.py`), `src/display/webassets/*` (the web UI bundle and
  `machine_profile_schema.h`), `lib/OTA/src/ca_bundle.c` and `src/display/controllerimages/*`. Without the fix below,
  the second run of any env therefore starts over.
- **Fix:** run `python fork/scripts/dev/prepare_checkout.py` once in a new checkout (a clone, `git worktree add`) before
  the first build. It creates those files through the build's own scripts, missing ones only, in about a second, and
  changes no image. `fork/scripts/dev/sync_master.sh` runs it in a new session worktree, and
  `fork/scripts/build/build_controller_images.sh` before its builds; `fork/scripts/sim.sh build` creates the display
  simulator's two in its copy of the checkout. A `pre:` script that comes to create a file under `src/`, `include/` or
  `lib/` needs it added to `prepare_checkout.py`. A branch that adds or removes a source file still costs one full build,
  which is right. Copy an image out of `.pio/build` before a run that could change the list, or build the envs you need
  in one `pio run` (`build_controller_images.sh` builds both slots in one run for that reason).

### 2.3 Two builds in one tree

- **Symptom:** builds fail with errors that make no sense while another session is building.
- **Cause:** two PlatformIO runs in one working tree write the same `.pio/build`.
- **Fix:** one PlatformIO run per working tree at a time; work in a worktree of your own.

### 2.4 Host tests do not build on Windows

- **Symptom:** `python -m platformio test -e native` cannot find `gcc` or `g++`; or `test_ota_loadtest` fails to compile.
- **Cause:** the native env needs a host compiler, which comes from WinLibs (`winget install
  BrechtSanders.WinLibs.POSIX.UCRT`). winget puts its `bin` on the user PATH, which a shell opened before the install does
  not see. `test_ota_loadtest` needs POSIX sockets, which Windows does not have.
- **Fix:** in Git Bash,
  `export PATH="$LOCALAPPDATA/Microsoft/WinGet/Packages/BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe/mingw64/bin:$PATH"`,
  and run `python -m platformio test -e native -i test_ota_loadtest`. CI runs every suite on Linux
  ([testing.md](testing.md) section 2).

## 3. The STM32 build and flashing

### 3.1 The first build takes about 15 minutes

- **Symptom:** the first `controller-stm32-blackpill` build seems to hang.
- **Cause:** it downloads the `ststm32@20.1.0` platform and the GCC 12 toolchain that `fork/platformio.ini` pins; the
  platform's default GCC 7.2 is too old for the C++17 the controller needs.
- **Fix:** run the first build in the background.

### 3.2 The port's libraries in `lib/` break the ESP32 builds

- **Symptom:** every ESP32 env fails on FreeRTOS headers.
- **Cause:** the compat library in `fork/stm32/lib/compat/` carries its own `freertos/*.h`. In the root `lib/`, which
  every env searches, they would shadow ESP-IDF's.
- **Fix:** keep the port's four libraries in `fork/stm32/lib/`, which only the STM32 envs add (`lib_extra_dirs`;
  [stm32-port.md](../architecture/stm32-port.md) section 2.1).

### 3.3 A test-fault build left behind

- **Symptom:** every build compiles everything again; `build_controller_images.sh` or `release_fork.sh` refuses to run.
- **Cause:** `PLATFORMIO_BUILD_FLAGS` is still set from a test-fault build (`-DGM_STM32_TEST_FAULT_KIND=<kind>`). A change of
  that variable changes every file's flags, and both scripts refuse while it is set, so that a build that faults on
  purpose never rides into the module or a release.
- **Fix:** unset it after the test-fault build, and flash a daily env again (not a `-faulttest` one). Check that the image
  you leave on the board has no fault trigger:
  `~/.platformio/packages/toolchain-gccarmnoneeabi/bin/arm-none-eabi-nm .pio/build/<env>/firmware.elf | grep
  gm_test_fault_poll` must print nothing ([faults-and-watchdog.md](../architecture/faults-and-watchdog.md) section 9.3).

### 3.4 Flashing over the ST-Link replaces more than the image

The BlackPill has a bootloader and two slots, and a new controller normally reaches it through the module
([releasing.md](../runbooks/releasing.md)). The ST-Link is for recovery and for the bootloader, and flashing over it
happens only when the owner asks, with the machine unplugged at the wall (AGENTS.md, hard rule 5). Each env's upload does
more than its name says:

- `python -m platformio run -e controller-stm32-blackpill-a -t upload` writes `slot.bin` (the slot header, sequence 1
  and confirmed, and the image) at slot A's address and erases slot B's first sector, so that the image just flashed is
  the one that starts. The fallback is gone with it. `GM_SLOT_TRIAL=1` in the environment leaves slot A unconfirmed, to
  watch it confirm itself after 60 s.
- `-e controller-stm32-blackpill -t upload` writes the old single-image layout at `0x08000000` and so overwrites the
  bootloader. It is the way back, not the daily path.
- `-e stm32-bootloader -t upload` writes the bootloader alone, in sector 0.
- `python fork/scripts/bench/slots_read.py` reads both slot headers and the bootloader's words over SWD without halting
  the chip ([firmware-update.md](../architecture/firmware-update.md) section 11.5).

### 3.5 OpenOCD cannot open the ST-Link

- **Symptom:** Windows shows code 28 for "STM32 STLink", and OpenOCD fails with "open failed".
- **Cause:** the owner's ST-Link, a V2 clone (`0483:3748`), needs the WinUSB driver.
- **Fix:** install it with Zadig ([environment.md](environment.md), flashing). With the BlackPill's USB-C also plugged
  in, the ST-Link's 3.3 V wire should be off.

## 4. The simulators

### 4.1 Port 8080 answers, but not with your build

- **Symptom:** the display simulator on `http://127.0.0.1:8080/` behaves like another branch, or like your older build.
- **Cause:** one display simulator runs at a time, and the port may belong to another checkout's, or to your own from
  before.
- **Fix:** talk to the port only after `bash fork/scripts/sim.sh wait` has succeeded, and `stop` your own before a new
  `run` ([testing.md](testing.md) section 3.2).

### 4.2 The display simulator run by hand in WSL

- **Symptom:** a command handed to `wsl.exe` arrives with its `$` expanded and its quotes gone; a build in WSL prints
  "not a git repository" and stamps an empty version; `npm ci` in WSL breaks the web app on Windows; an edit under
  `~/.cache/gm-sim/` disappears.
- **Cause:** `wsl.exe` without `-e` hands its command line to a login shell, which expands it again. Linux git cannot read
  a worktree made by Windows git. `web/node_modules` holds Windows binaries, so the web UI bundle must be built on
  Windows. The simulator is compiled from a copy of the checkout on WSL's own disk, which every build overwrites.
- **Fix:** use `fork/scripts/sim.sh`, which handles all of these, and edit the checkout, never the copy
  ([environment.md](environment.md), WSL2).

### 4.3 A BlackPill simulator run is slow

- **Symptom:** a run takes several times longer than usual.
- **Cause:** its speed follows the PC's load: another session compiling can slow it several times over (L-178).
- **Fix:** none needed for correctness: the simulator is deterministic and the Robot log tester counts virtual time, so
  the results do not change. For speed, run it on a quiet PC.

### 4.4 Renode waits without a word

- **Symptom:** `stm32 run` or `stm32 test` prints nothing and never ends.
- **Cause:** a C# model that does not compile, or any error in a Renode script, makes Renode wait silently:
  `run.sh --for` until its wall-time limit, `run.sh` without `--for` (as in `stm32 run --heat 93`) until Ctrl+C or
  `bash fork/scripts/sim.sh stm32 stop`, and `renode-test` until the suite's time limit.
- **Fix:** the README's "Known gaps" ([fork/sim-stm32/README.md](../../sim-stm32/README.md)) says how to see the
  compiler's errors.

### 4.5 `stm32 status` does not see a test run

- **Symptom:** `bash fork/scripts/sim.sh stm32 status` says no BlackPill simulator runs, but Renode is busy, or
  `stm32 stop` leaves it running.
- **Cause:** `stm32 status` and `stm32 stop` see only the Renode that `stm32 run` started. A `stm32 test` run, or a
  Renode started by hand, is not listed.
- **Fix:** check `ps` in WSL before a long run. Stop a test run with Ctrl+C in its terminal, which ends its whole process
  group, or bound it with `GM_STM32_TEST_LIMIT`.

### 4.6 A Renode hook never fires

- **Symptom:** a CPU hook set at a function's address never runs.
- **Cause:** the host's GNU `nm` prints Thumb functions at their odd symbol value; the program counter is even, so a hook
  at the odd address never fires.
- **Fix:** clear bit 0 of the address, as `fork/sim-stm32/run.sh` does for its own hooks, or read it with
  `arm-none-eabi-nm`.

### 4.7 Changing the simulated chip

- A Renode platform file cannot replace an entry it takes with `using`, so `fork/sim-stm32/blackpill_f411ce.repl` is the
  whole F411 description: change peripherals there (L-181).
- The flash model sees CPU writes only while the flash interface is unlocked; a write while it is locked lands unchecked.
  Checking writes at all times would route every read from flash through the bus and made the boot four times slower.

### 4.8 Writing Robot tests

| Symptom | Cause | Fix |
|---|---|---|
| A test passes alone and fails in a full run | It reads firmware state after a pause of the log tester. The pause lands at the end of a quantum, or not at all when the line was already logged, and the firmware moves on: the application clears BKP18R and BKP19R as soon as it has read them | Take values and times from the lines the hooks log: `RCC_CSR` at the bootloader's first instruction, BKP18R and BKP19R at the application's, and the virtual time at the end of every line (` t=`, read with `Time Of` in `tests/common.resource`) (L-181) |
| Bytes sent to the bootloader's update mode are lost | J1 bytes sent before the update mode has started USART2 and its DMA are lost, as on the chip | `Wait For The Update Mode` (`tests/common.resource`), which waits for the `runUpdate` mark and then 10 ms |
| A line that was logged is never found | The log tester drops the entries before a match | Wait for log lines in the order they appear |
| `Should Not Be In Log` fails on a line from before the point it should check | It also checks the lines the log tester still holds | Wait with `keep=true` from the point the check should start (`safety.robot`, the fault test) |
| Commands sent at link up are ignored | The controller's J1 link comes up about a second before it takes commands; the pump's one-second zero-cross count sits between (L-193) | Send them again, as the module and the stand-in do |
| A stand-in line's ` t=` is earlier than the controller line it reacts to | The module stand-in stamps its lines with the start of the 10 ms step it ran in | Take times from the hooks and the plant |
| A fault-image test's lines are missing from `controller-log.txt` | The tests on the test-fault image use their own trace file | Read `faulttest/controller-log.txt` in the results folder |
| After a thermal-runaway stop the outputs stay off whatever the test sends | The stop latches until a restart, by design | To check that it holds against the module's whole state, `module_pings 0` then `1` makes the stand-in send it all again (L-T86-1) |

### 4.9 The display simulator exits with code 13

- **Symptom:** the display simulator ends with exit status 13 (-13 in `run_suite.py`: killed by signal 13), often when a
  client has just closed its WebSocket; every sim test after it fails with `Connection refused`.
- **Cause:** SIGPIPE. Its web server writes with `send()` and no `MSG_NOSIGNAL`: after a client's reset the first write
  fails, the second raises SIGPIPE, and SIGPIPE ends a program by default (VERIFIED in the simulator 2026-12-11: a
  client that resets while replies wait to be sent ends it with exit status -13, #295). Nothing in the firmware under test
  is at fault (L-184).
- **Fix:** `AsyncWebServer::begin()` in `sim/web/ESPAsyncWebServer.cpp` ignores SIGPIPE, so the write fails and only that
  connection ends; `ClientResetTests` in the sim tests checks it. Upstream's simulator still has it, so a run with
  `--upstream` can still end this way.

### 4.10 A sim test early in the suite fails with "no Default profile" or "stayed in standby mode"

- **Symptom:** a test of `BrewTests` gets `no Default profile` (its `req:profiles:list` was answered
  `Update in progress`), or `the machine stayed in standby mode`, and the simulator log shows
  `controller update: waiting for Standby before the update` near its start.
- **Cause:** the fork's simulator updates its stand-in controller at start. Until that update sends, the status reads
  "ready", so a test may leave Standby first; the update then waits for the next Standby and runs during a later test,
  refusing profile requests and restarting the controller (#295).
- **Fix:** `run_suite.py`, which `fork/scripts/sim.sh test` and CI run, starts the tests once the controller log shows
  `controller update: slot B runs sim-new, confirmed`. Against a simulator you started yourself, wait for that line in
  `/api/controller/log` before you run `unittest`.

## 5. The module

### 5.1 The web UI is empty or out of date

- **Symptom:** the module, or a display env, serves an empty web UI, or one without a recent change under `web/src`.
- **Cause:** the bundle in `src/display/webassets/` is git-ignored and built by `scripts/build_webui.sh`, never by
  `pio run`, so a fresh clone has none and a stale one is embedded without a word (L-136).
- **Fix:** run `bash scripts/build_webui.sh` (Git Bash) before a display build, and again whenever anything under
  `web/src` changed. `fork/scripts/sim.sh build` rebuilds it itself when `web/` is newer than the bundle.

### 5.2 `build_webui.sh` leaves `web/node_modules` broken

- **Symptom:** the script fails halfway, and the web app no longer builds.
- **Cause:** it runs `npm ci`, which first deletes `web/node_modules`. A Vite dev server running from `web/`
  (`npm run dev`) locks a `.node` file there, and the delete stops halfway.
- **Fix:** stop the dev server first. To repair the tree, run `npm install` in `web/`, then the script's later steps by
  hand: `npm run build`, the three `gzip -f` lines and the `embed_webui.py` line.

### 5.3 The module does not carry the controller images

- **Symptom:** the build of `display-headless-n16r8` warns "no controller images; this module will not update the
  controller", or stops on images from another build.
- **Cause:** the module embeds the BlackPill's two slot builds from `src/display/controllerimages/` (git-ignored) and
  updates the controller from them; it checks that they carry its own version stamp
  ([firmware-update.md](../architecture/firmware-update.md) section 11.3).
- **Fix:** run `bash fork/scripts/build/build_controller_images.sh` before the module's build, in the same tree, and
  again whenever the controller's code changed. It refuses while `PLATFORMIO_BUILD_FLAGS` is set (section 3.3), builds
  both slots in one run and writes the generated files before the module's build, because of section 2.2.

### 5.4 esptool does not start

- **Symptom:** an upload to the module fails before it starts, on a missing Python module such as `intelhex`.
- **Cause:** PlatformIO's esptool 4.9.0 (`tool-esptoolpy`) runs in the Python PlatformIO runs from, and does not bring
  the packages it needs: `intelhex` for esptool, `cryptography` and `ecdsa` for espsecure, `PyYAML`, `bitstring` and
  `reedsolo` for espefuse.
- **Fix:** install them into that Python ([environment.md](environment.md) has the command; L-160).

### 5.5 The upload goes to the BlackPill's port

- **Symptom:** a module upload opens the wrong COM port.
- **Fix:** always pass `--upload-port COM3` (the module's CH343 port on the owner's PC; it also carries the module's log
  at 115200 baud), or PlatformIO may pick the BlackPill's port ([module.md](../hardware/module.md) section 5.2).

### 5.6 After a start the machine stays in Standby, or the update waits

- **Symptom:** after the module starts, the machine stays in Standby for up to a minute before it enters its startup
  mode (the owner's is Brew); or a controller update does not start.
- **Cause:** the module's start-up check for a controller update goes before the startup mode: the machine stays in
  Standby until the check has decided, for at most 60 s, then enters its startup mode. The update waits for Standby only
  if a mode is selected during the check, or if the check takes over 60 s
  ([firmware-update.md](../architecture/firmware-update.md) section 8.3).
- **Fix:** wait. If the update waits for Standby, `python fork/scripts/bench/gm.py mode standby` sends what the web UI's
  Standby button sends; it changes the machine, so only when the owner asked for it (AGENTS.md, Working with the owner).

## 6. The machine

### 6.1 Brew off mains ends in "Heater runaway"

- **Symptom:** with the machine unplugged at the wall and the BlackPill on ST-Link or USB power, Brew ends in
  `Heater runaway` in the controller's log and "Boiler not heating, check thermocouple" on the module (a build from before
  #352: "Temperature error, restart..."), one window (10 to 45 s) after the heater goes to full.
- **Cause:** builds with the heater-rise trip (`GM_HEATER_RISE_TRIP`) do this: those from T-77 up to T-95 (L-198) and
  those since [ADR 43](../adr/0043-the-heater-rise-check-is-on.md); the builds between have it off
  ([ADR 26](../adr/0026-the-heater-rise-check-is-off.md)). Which build the machine runs is in the
  [docs' README](../README.md). Off mains the heater warms nothing, which is what the check looks for: the check works,
  the build is not at fault.
- **Fix:** keep benches off mains in Standby. A trial image that trips it before its 60 s confirm stays unconfirmed for
  that boot and confirms at the next one on mains
  ([faults-and-watchdog.md](../architecture/faults-and-watchdog.md) section 7.8).

### 6.2 No log on the BlackPill's USB-C port

- **Symptom:** the controller's USB port (COM4 on the owner's PC) shows nothing.
- **Cause:** the controller logs on it only while a host holds DTR. Each boot waits about 5 s; the `[boot]`
  report, with the reset cause and the last stop, comes when the port opens.
- **Fix:** read it with `fork/scripts/bench/stm32_log.py`, which holds DTR and reopens the port after every reset. With
  both boards built with `GM_REMOTE_LOG`, `fork/scripts/bench/remote_log.py` reads the same log over Wi-Fi with no cable
  ([fork/scripts/bench/README.md](../../scripts/bench/README.md)).

### 6.3 Windows does not find the BlackPill again after a reset

- **Symptom:** after a watchdog reset Windows reports code 43 for the BlackPill's USB port.
- **Cause:** it happened once through a USB hub, and replugging straight into the PC fixed it (L-155).
- **Fix:** plug the BlackPill's USB-C straight into the PC.

### 6.4 A COM port or the ST-Link is busy

- **Symptom:** a flash, a reset or a log reader cannot open its port, or OpenOCD cannot reach the ST-Link.
- **Cause:** Windows opens a COM port for one program at a time, and the ST-Link serves one OpenOCD session.
- **Fix:** stop a log reader before flashing or resetting through its port, and never run two OpenOCD sessions at once.
  `stm32_log.py` passes commands on from a `<logfile>.cmd` file, so its port needs no second program.

### 6.5 Cables before mains goes back on

The owner keeps J1 connected when the module is flashed (four loose wires at the module). That is fine with the machine
unplugged at the wall (L-167, L-171); unplug the module's USB-C and the ST-Link before mains goes back on. The rules for
work on the machine are in [mains-test-rules.md](../safety/mains-test-rules.md).
