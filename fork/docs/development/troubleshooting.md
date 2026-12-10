# Gotchas

## 8. Gotchas

- PlatformIO is not on PATH. Run it as `python -m platformio`, with `PYTHONUTF8=1` on Windows
  to avoid cp1252 console errors.
- The first STM32 build downloads the `ststm32` platform and a GCC 12 toolchain (about 15
  minutes here). The platform default GCC 7.2 is too old for C++17.
- The STM32 shim must stay outside `lib/`: there its `freertos/*.h` shadow ESP-IDF's in every
  ESP32 env (stm32-port.md section 2.1).
- A display firmware built without `scripts/build_webui.sh` serves an empty web UI (L-136). The bundle in `src/display/webassets/` is git-ignored: a fresh clone needs `scripts/build_webui.sh` (Git Bash, Node 26 works) before the final build.
  **Run it again whenever anything under `web/src` changed** (T-26 did): the bundle is never rebuilt by `pio run`, so a
  stale one is embedded silently. On 2026-12-07 the main checkout's bundle dated from 2026-12-06 and lacked T-26 (L-167).
- With the T-77 check on (`gaggifree2`, L-198; no build since T-95 has it), Brew with the machine unplugged at the wall (BlackPill on ST-Link or USB
  power) ends in `Heater runaway` and "Temperature error, restart..." about 30 s after the heater goes to full: the heater
  warms nothing, which is what the check looks for. Keep benches off mains in Standby. A trial image that trips it before
  its 60 s confirm stays unconfirmed for that boot and confirms at the next one on mains (faults-and-watchdog.md section 7.8).
- Since T-31 (2026-12-08) `display-headless-n16r8` embeds the BlackPill's two slot builds from `src/display/controllerimages/`
  (git-ignored). Run `fork/scripts/build/build_controller_images.sh` (Git Bash) before the module's build, in the same tree: without the
  images the build warns and the module never updates the controller; images from another build stop the module's build.
  Why the next gotcha happens (found in T-31): PlatformIO hashes the **names** of the source files under `src/` and `lib/`,
  and any new one wipes `.pio/build` for every env at the next `pio run`. In a fresh clone the first build creates
  `src/version.h`, so the script builds both slots in one `pio run` (T-38: CI's fresh clone lost slot A's image). Generated files that first appear during a build
  (`ca_bundle.c`, `webassets/machine_profile_schema.h`, the module's stub `controllerimages/` files) therefore wipe the image
  just built. The script writes the `controllerimages/` files itself, before the module's build, for that reason.
- **A new checkout's second build used to compile everything again** (L-167, L-189, fixed in T-66, L-211). The first
  build of a fresh tree creates source files (`src/version.h`, `src/display/webassets/*`, `lib/OTA/src/ca_bundle.c`,
  `src/display/controllerimages/*`) after PlatformIO has taken its project checksum, so the next `pio run` of **any**
  env wiped `.pio/build` for every env. `python fork/scripts/dev/prepare_checkout.py` creates those files first (missing ones only,
  about a second). `fork/scripts/dev/sync_master.sh` runs it in a session worktree, and `fork/scripts/build/build_controller_images.sh`
  before its builds. In any other new checkout (a clone, `git worktree add`) run it once before the first build. A pre:
  script that gains a generated file under `src/`, `include/` or `lib/` needs it added there. A branch that adds or
  removes a source file still costs one full build, which is right.
- `gh repo fork --clone` pulls the full history, about 955 MB. Use shallow clones.
- Default branch names differ: `master` (GaggiMate), `main` (Gaggiuino; source is on
  `release/stm32-blackpill`), `HEAD` (CoffeeHat).
- Python on this Windows console defaulted to cp1252 and crashed on some characters in fetched
  HTML. Use `sys.stdout.reconfigure(encoding="utf-8")`; `python -I` ignores
  `PYTHONIOENCODING`.
- **Actions are on since 2026-12-08 (T-38), so every push to the fork now runs workflows** (public logs). Upstream's
  `build.yml`, `build-nightly.yml` and `pr-flash.yml` are disabled in the repo's settings, not in the files: do not
  enable them (releasing.md section 4). A new upstream workflow arrives enabled with an upstream merge: check it then.
  A pushed `v*` tag, a test build's included, starts only upstream's read-only `check.yml` and `ota-testbench.yml` (L-177), and
  `fork/scripts/release/release_fork.sh` refuses to run while any workflow that publishes releases is active on the fork.
- `gh` on this fork can pick upstream as the target. Always pass `-R pvyleta/gaggimate` to `gh pr`, `gh run` and the like.

Bench (the owner's Windows PC, 2026-12-06):

- **BlackPill flashing** goes over the owner's ST-Link clone (V2, `0483:3748`) with
  `upload_protocol = stlink`. Windows needed the WinUSB driver on it, installed by the owner with
  Zadig. With the BlackPill's USB-C also plugged in, the ST-Link's 3.3 V wire should be off.
- **The BlackPill has a bootloader since 2026-12-07 (T-30), v2 since 2026-12-08 (T-32).** A new controller normally arrives
  through the module (releasing.md section 1). Over the ST-Link, `-e controller-stm32-blackpill-a -t upload` writes slot A as
  sequence 1 and erases slot B, so it also drops the fallback. `-e controller-stm32-blackpill -t upload` writes the old
  layout at `0x08000000` and removes the bootloader: that is the way back, not the daily path. The bootloader itself is
  flashed only with `-e stm32-bootloader -t upload`. `fork/scripts/bench/slots_read.py` reads both slot headers over SWD.
- **Since T-35 the module's start-up update goes before the startup mode** (the owner's is Brew): the machine stays in
  Standby until the check has decided, for at most 60 s, then enters Brew (firmware-update.md section 8.3). The update waits for Standby
  only if a mode is selected during the check, or if the check takes over 60 s. Then run
  `python fork/scripts/bench/gm.py mode standby` (what the web UI's Standby button sends).
- **The owner keeps J1 connected** when the module is flashed (four loose wires at the module). That is fine with the
  machine unplugged at the wall (L-167, L-171); unplug the module's USB-C and the ST-Link before mains goes back on.
- **Plug the BlackPill's USB-C straight into the PC.** Through a USB hub, Windows once failed to
  re-detect it after a watchdog reset (code 43) until it was replugged (L-155).
- The controller logs on its USB-C port (COM4 here) only while a host holds DTR. Each boot
  waits about 5 s, then runs the hardware check; the `[boot]` report comes when the port opens.
- **Module flashing** goes over its CH343 port (COM3 here, also its log at 115200). PlatformIO's
  esptool 4.9.0 (`tool-esptoolpy`) does not bring its Python packages along. Since 2026-12-07
  they are all installed in the Python PlatformIO runs from, the Microsoft Store Python 3.13
  (user site-packages): `intelhex` for esptool, `cryptography` and `ecdsa` for espsecure,
  `PyYAML`, `bitstring` and `reedsolo` for espefuse. No stand-in on `PYTHONPATH` is needed any
  more (L-160). Always pass `--upload-port COM3`, or PlatformIO may pick the BlackPill's port.
- A COM port, and the ST-Link, serve one program at a time: stop a log reader before flashing
  or resetting through that port, and never run two OpenOCD sessions or two PlatformIO builds in
  the same tree at once (two sessions building into `.pio/build` together made builds fail).
- After a `PLATFORMIO_BUILD_FLAGS` change the next build recompiles everything. Unset the
  variable after a test-fault build, and check `arm-none-eabi-nm ... | grep gm_test_fault_poll`
  finds nothing in the image you leave on the board.
- `python -m platformio test -e native` needs `gcc`/`g++` on PATH. Here they come from WinLibs (winget
  `BrechtSanders.WinLibs.POSIX.UCRT`, T-09), and its `bin` is on the user PATH, so a shell opened before the install does not see it:
  in Git Bash, `export PATH="$LOCALAPPDATA/Microsoft/WinGet/Packages/BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe/mingw64/bin:$PATH"`.
  `test_ota_loadtest` cannot build on Windows (POSIX sockets); run `python -m platformio test -e native -i test_ota_loadtest` there (exit 0, 190 cases since T-19).
- **`scripts/build_webui.sh` runs `npm ci`, which first deletes `web/node_modules`.** With a Vite dev server running from
  `web/` (`npm run dev`), the delete stops halfway on a locked `.node` file and leaves the tree broken (2026-12-07,
  T-22). Stop the dev server first. Otherwise run `npm install` in `web/` to repair the tree, then the script's later
  steps by hand (`npm run build`, the three `gzip -f` lines, `python scripts/embed_webui.py`).
- `core.autocrlf` is `true` on this machine. The repo's `.editorconfig` wants LF. Git
  normalises on commit, but check the diff for stray line-ending changes.
- **Simulator in WSL2 (SQ-07, L-176).** Use `fork/scripts/sim.sh`, which handles these: `wsl.exe` without `-e` hands its
  command line to a login shell that expands `$` and quotes again; Linux git cannot read a worktree made by Windows git,
  so WSL builds print "not a git repository" and stamp an empty version; the web UI bundle must be built on Windows
  (`web/node_modules` holds Windows binaries), and `scripts/build_webui.sh` is CRLF in the working tree, which Linux
  bash rejects. Since T-62 (L-192) it compiles the display sim from a copy of the checkout on WSL's own disk, which
  every build overwrites: edit the checkout, never the copy.
- **BlackPill sim in WSL2 (SQ-07 stage 4a, L-178).** Its speed follows the PC's load (30 s virtual in 35 s on a quiet
  PC; 12 s in up to 139 s while another session compiled). Results do not change, since the sim is deterministic and
  the Robot log tester counts virtual time, but a run that couples to the wall clock (stage 5, `display-sim`) needs a
  quiet PC. The host's GNU `nm` prints Thumb functions at odd addresses; a Renode hook there never fires, so
  `fork/sim-stm32/run.sh` clears bit 0.
- **BlackPill sim models (SQ-07 stage 4b, L-181).** A Renode platform file cannot replace an entry it takes with `using`,
  so `fork/sim-stm32/blackpill_f411ce.repl` is the whole F411 description; change peripherals there. The flash model sees CPU
  writes only while the flash interface is unlocked (marking flash for the bus at all times made the boot four times
  slower). **Never read firmware state after a log tester pause in a test:** the pause lands at the end of a quantum, or
  not at all when the line was already logged, and the firmware moves on (the application clears BKP18R and BKP19R as
  soon as it has read them). `run.sh`'s hooks log `RCC_CSR` at the bootloader's first instruction and BKP18R/BKP19R at
  the application's, and end every line with its virtual time (` t=`, read with `Time Of` in
  `fork/sim-stm32/tests/common.resource`): take values and times from those lines. The first version of the watchdog test
  read BKP18R after a pause; it failed in a full run and passed alone. J1 bytes sent before the update mode has
  started USART2 and its DMA are lost, as on the chip: wait 10 ms after the `runUpdate` mark. The Robot log tester drops
  entries before a match, so wait for log lines in the order they appear.
- **BlackPill sim plant (SQ-07 stage 4c, L-193).** A C# model that does not compile, or any error in a Renode script,
  makes Renode wait without a word: `run.sh --for` until its wall-time limit, `run.sh` without `--for` (as in
  `stm32 run --heat 93`) until Ctrl+C or `fork/scripts/sim.sh stm32 stop`, `renode-test` until the suite's time limit;
  `fork/sim-stm32/README.md` (known gaps) says how to see the compiler's errors. The controller's J1 link comes up about a second before it takes commands (the
  pump's one-second zero-cross count sits between), so commands sent at link up are dropped; the module, and the
  stand-in, send them again. `fork/scripts/sim.sh stm32 status` lists only `stm32 run`: a `stm32 test` run or a Renode
  started by hand is not listed, so check `ps` in WSL too before a long run (T-64).
- **BlackPill sim safety tests (SQ-07 stage 4d, L-T86-1).** The module stand-in stamps its lines with the start of the
  10 ms step it ran in, so its ` t=` can be earlier than the controller line it reacts to: take times from the hooks and
  the plant. `Should Not Be In Log` also checks the lines the log tester still holds, so wait with `keep=true` from the
  point the check should start (`safety.robot`, the fault test). The fault-image tests use their own trace file,
  `faulttest/controller-log.txt` in the results folder. A thermal-runaway stop latches until a restart; the stand-in's
  `module_pings 0` then `1` re-sends its whole state, the way to check that.
- `docs.gaggimate.eu/docs/sourcing` is a 404; the pages are `sourcing-pcb`, `pinout`,
  `flashing`.

## Facts to fold in (from the architecture docs' cleanup, #209)

Moved here on 2026-12-10 as they were recorded; this doc's own cleanup folds them into its text.

### L-189

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (the sim builds), DERIVED (the firmware envs)

**A new checkout's second build started over because the build itself adds source files (2026-12-09).** PlatformIO keeps a checksum of the project's configuration and of the names of the `.c/.cc/.cpp/.h/.hpp/.s/.S` files under `src/`, `include/` and `lib/` (`compute_project_checksum` in `platformio/project/helpers.py`), takes it before the build starts, and deletes the env's build folder when it differs from the last build's `project.checksum` (`clean_build_dir` in `platformio/run/helpers.py`). In a new checkout, `display-sim`'s `pre:` scripts create `src/version.h` (`auto_firmware_version.py`) and `src/display/webassets/machine_profile_schema.h` (`generate_machine_profile_schema.py`, through `sim_webui_dep.py`) after that, so the second build compiled all 291 files again (about 170 s, WSL2 on the owner's PC). `fork/scripts/sim.sh build` now creates both files first. In a new worktree with the fix: first build 291 files in 63 s (web UI bundle not rebuilt in that run), second 4 files in 22 s (the files that include `version.h`, whose build time changes), and `run --headless` answered `/api/status` on 127.0.0.1:8080. The firmware envs share both `pre:` scripts (`embed_webui_pre.py` runs the schema script), so a new worktree's second Windows build very likely starts over too (T-66).

**Source:** PlatformIO source in `~/.venvs/pio` (WSL); `fork/scripts/sim.sh`
