# SQ-07: Simulate the machine on the PC

| | |
|---|---|
| Status | in progress |
| Opened | 2026-12-08 |
| Owner at the machine | no. Stage 1 needed the owner at the PC once, to install WSL2 (done 2026-12-08) |
| Touches | tools and docs (stages 1 to 3); sim-only code in `sim/` or a new sim folder, behind `GAGGIMATE_SIM` or a new `GM_SIM_*` flag (stages 4 and 5) |

## 1. The question

Testing on the machine is slow and risky, and most new features do not need the real hardware. The owner's words
(2026-12-08): "testing the code on hw is pretty difficult and most of my new features do not require the real HW", and
"I would like to then end up with a simulation of the whole setup, so that I can verify in sim even things like fw
upgrade."

So the quest has three goals, in this order:

1. Run upstream's desktop simulator of the display firmware on the owner's Windows PC, through WSL2.
2. Make a sim run the expected test for new features in AGENTS.md. For many changes it can stand in for a test on the
   machine.
3. Find out whether the BlackPill can be simulated too. If it can, join both simulators into one simulated machine,
   where even a controller firmware update through the module (SQ-02) can be checked.

## 2. What we know (2026-12-08)

### 2.1 Upstream's display simulator

- **It exists.** `[env:display-sim]` (`platform = native`) builds the real display firmware from `src/display/` for the
  PC. The LVGL UI opens in an SDL2 window, the web UI is served on `http://localhost:8080`, and settings, profiles and
  history persist under `sim_data/`. VERIFIED (code: `platformio.ini`, `[env:display-sim]`; `sim/README.md`).
- **The controller is a mock.** `sim/comms/` replaces the `GaggiMateClient` facade, so no transport (BLE or J1 UART) is
  exercised. `MockController` is an 82-line first-order model of boiler temperature, pressure, flow and weight. It is
  fine for UI flows and useless for tuning. VERIFIED (code: `sim/comms/MockController.cpp`).
- **Left out of the build:** `src/display/drivers/` (so the fork's `HeadlessDriver.h`), MQTT, HomeKit, mDNS, the Wi-Fi
  watchdogs, BLE scales and Improv. Firmware OTA is stubbed (`sim/web/GitHubOTA.h`). VERIFIED (code: `build_src_filter`
  of `[env:display-sim]`; `#ifndef GAGGIMATE_SIM` guards in `src/display/core/Controller.cpp`).
- **No fork flags are set.** `[env:display-sim]` sets none of `GM_REMOTE_LOG` or the other `GM_*` flags, so the
  controller log over Wi-Fi (SQ-03) is not in the sim. VERIFIED (code). Whether the module side of SQ-02 (controller
  update through the module, `src/display/core/ControllerSlots.cpp`) builds and does anything in the sim is unchecked.
- **POSIX only.** `sim/web/ESPAsyncWebServer.cpp` uses `sys/socket.h`, `poll.h` and `arpa/inet.h`, and
  `sim/web/web_ui_blob_sim.S` knows only Mach-O (`__APPLE__`) and ELF. VERIFIED (code). So the MinGW GCC installed for
  T-09 cannot build it on Windows, and WSL2 (Linux inside Windows) is the standard way round. DERIVED.
- **It needs SDL2** through `sdl2-config`, and the web UI bundle from `scripts/build_webui.sh` (Node 22). VERIFIED
  (code: `platformio.ini`; `sim/README.md`).

### 2.2 The owner's PC

- WSL was not installed on 2026-12-08 (`wsl -l -v`). The owner installed WSL 3.0.5 and Ubuntu the same day. VERIFIED
  (owner's terminal).
- Git has `core.autocrlf=true` (AGENTS.md), and `scripts/build_webui.sh` is CRLF in the working tree, which Linux bash
  rejects. VERIFIED (`file`, 2026-12-08). The web UI bundle is built on Windows anyway (stage 1 result).
- PlatformIO wipes `.pio/build` for every env when its project checksum changes (HANDOVER.md, the gotcha on generated
  files; L-169). A worktree built from both Windows and WSL might wipe each other's builds, because the paths differ.
  Not tested: stage 1 keeps WSL builds out of the Windows `.pio` folder instead.

### 2.3 The BlackPill side

- The controller runs on an STM32F411CE (`board = blackpill_f411ce`) with FreeRTOS, built by
  `controller-stm32-blackpill` and its A/B slot envs. A separate bare-metal bootloader (`stm32-bootloader`, 16 KB at
  `0x08000000`, `src/stm32_bootloader/`) takes updates from the module over J1 (SQ-02). VERIFIED (code: `platformio.ini`).
- J1 is USART2 on PA2/PA3. Logging goes over USB CDC. The board reads a MAX31855 thermocouple and an ADS ADC for
  pressure, and has an independent watchdog (IWDG) and a task watchdog. VERIFIED (doc: STM32-PORT.md sections 5 and 9).

## 3. The idea

Three layers, each useful on its own:

1. **Display sim** (stage 1): upstream's `display-sim` in WSL2. It covers the web UI, profiles, settings, shot
   history, the brew and steam flows of the display's state machine, and the simulated scale.
2. **BlackPill sim** (stages 3 and 4): run the controller firmware off the board. Candidates, to be weighed in stage 3:
   - **A. Renode**, an open-source emulator for microcontroller boards, running the real controller and bootloader
     images. It has STM32F4 models and lets you write models for the rest (thermocouple, pressure ADC, zero-cross,
     heater and pump), and it can connect a UART to a host socket or pseudo-terminal. UNVERIFIED (to check in stage 3).
     The only candidate that could run the real bootloader and flash writes, which a firmware-update test needs.
   - **B. A host build of the controller**, the way `display-sim` builds the display: fast and simple, but without the
     bootloader, flash, watchdog or real timing, so it cannot check a firmware update faithfully.
   - **C. QEMU.** Mainline QEMU models a few STM32F4 boards, with fewer peripherals than Renode. UNVERIFIED.
3. **Whole machine** (stage 5): `display-sim` built with the real J1 transport instead of the mock, talking over a
   virtual serial line to the simulated BlackPill. Then a brew, a link drop, the controller log (SQ-03) and a controller
   update through the module (SQ-02), including a failed one, can all be run on the PC.

## 4. Stages

Stages 4 and 5 are provisional. Stage 3 rewrites them from what it finds.

### Stage 1: Display sim in WSL2

- **Needs:** WSL2 with Ubuntu (installed by the owner on 2026-12-08). No machine.
- **Do:**
  - In Ubuntu, install `build-essential`, `libsdl2-dev`, Python with PlatformIO, and Node 22.
  - Decide where WSL builds run from: the Windows worktree through `/mnt/c` (no syncing, slower file access) or a clone
    in the Linux file system. Measure the first and an incremental build. Keep WSL build output out of the Windows
    `.pio` folder.
  - Check line endings of the scripts the build runs under Linux.
  - Build and run `display-sim`. Open the web UI from Windows at `http://localhost:8080`, and take a screenshot with
    `--screenshot`.
  - Write a one-command way for an agent in a Windows shell to build, start and stop the sim from its own worktree.
- **Done when:** an agent builds and starts `display-sim` from a worktree with one command, the web UI loads from
  Windows, and the steps are in HANDOVER.md.
- **Result (2026-12-08, done, L-176):** BENCH on the PC, no machine.
  - Ubuntu 26.04 in WSL2: `build-essential` (GCC 15.2), `libsdl2-dev` (SDL 2.32.10), `python3-venv`, `python3-pil`;
    PlatformIO 6.2.0 (same as Windows) in `~/.venvs/pio`. All installed by `scripts/sim.sh setup`.
  - Q1: builds read the Windows checkout through `/mnt/c`, with `PLATFORMIO_WORKSPACE_DIR` at
    `~/.cache/gm-sim/<checkout>-<hash>`. Clean build 18 s once the libraries are downloaded (about 55 s with the
    download), 5 s with no change. Fast enough, so no Linux clone and no syncing.
  - The web UI bundle is built on Windows (17 s), called from WSL through Windows interop when `web/` is newer than
    `web_ui.bin`. `npm ci` in WSL would swap the Windows binaries in `web/node_modules` for Linux ones.
  - **The fork had broken the sim build.** T-02 made `WebUIPlugin.cpp` read `OTA_CONTROLLER_UPDATES_ENABLED` from
    `lib/OTA/src/GitHubOTA.h`, and the sim builds against its own stub `sim/web/GitHubOTA.h`, which lacked it. The
    stub now mirrors the constant (7 lines, sim only).
  - Checked from Windows: `GET /` (the web UI, 200), `GET /api/status`, and `evt:status` events over `/ws`. The
    headless screenshot (`SDL_VIDEODRIVER=offscreen`) shows the setup wizard on a fresh `sim_data/`. The windowed run
    started under WSLg with no SDL error; I did not look at the window.
  - `scripts/sim.sh` (`setup`, `build`, `run [--headless] [--ap] [--sd]`, `shot`, `status`, `stop`, `webui`, `reset`)
    runs from Git Bash, from PowerShell (`bash` there is WSL's) and in Ubuntu. It refuses to start a second simulator,
    because all of them use port 8080. `.gitattributes` keeps it LF.
  - Gotchas, all handled in the script: `wsl.exe` without `-e` re-parses its command line in a login shell; Linux git
    cannot read a Windows-made worktree, so the version stamp is empty (harmless, the update code is a stub).

### Stage 2: The sim test in AGENTS.md

- **Needs:** stage 1.
- **Do:** add a testing section to AGENTS.md: new features are exercised in the sim (and in host tests for controller
  logic); when a sim run can stand in for a test on the machine, and when it cannot (safety paths, J1 timing, pins and
  peripherals, flashing and the bootloader, anything on mains). Add "sim-tested" as its own claim next to "built",
  "host-tested" and "verified on the machine" (hard rule 7).
- **Done when:** AGENTS.md says it, and TASKS.md's protocol does not contradict it.
- **Result (2026-12-08, done):** AGENTS.md has a Testing section (simulator for the module, host tests for the
  controller, when a sim run is enough, what still needs the machine), and hard rule 7 names "sim-tested". TASKS.md
  protocol step 7 points to it.

### Stage 3: Can the BlackPill be simulated?

- **Needs:** nothing from the owner. Independent of stages 1 and 2.
- **Do:**
  - List what the controller and bootloader images touch on the STM32F411: clocks, GPIO, EXTI (zero-cross), timers,
    USART2 (J1), USB CDC, SPI (MAX31855), I2C (ADC), flash erase and write, IWDG, backup registers or RTC (post-mortem),
    and anything else.
  - For options A, B and C in section 3, find which of these each models, what would have to be written, and how a
    UART would reach `display-sim` in WSL.
  - Try the lead option as far as a time box allows: the real bootloader and controller images booting, with log
    output.
  - Judge whether stage 5's firmware-update test is reachable, and at what cost.
- **Done when:** a written verdict with a recommended option and its cost, a boot log if the trial got that far, and
  stages 4 and 5 rewritten to match. All in `side-quests/SQ-07/`.

### Stage 4: BlackPill sim (provisional)

- **Needs:** stage 3 says go.
- **Do:** run the real controller image in the chosen simulator, with models for the boiler (heat in, heat lost), the
  pressure sensor, the zero-cross signal, and the heater, pump and valve outputs. Make the controller's own safety
  paths testable: the thermal-runaway shutoff, the 20 s link-loss stop, the fail-safe and the task watchdog.
- **Done when:** the image boots, heats a simulated boiler to the setpoint, and each safety path trips in the sim.

### Stage 5: The whole machine (provisional)

- **Needs:** stages 1 and 4.
- **Do:** build `display-sim` with the real J1 transport and connect it to the simulated BlackPill. Run a brew, a link
  drop, the controller log over the sim's web server, and a controller update through the module (SQ-02), including
  one that fails part-way.
- **Done when:** each of those runs on the PC, with one command to start the whole setup.

## 5. Risks and limits

- A sim is not the machine. Timing, electrical faults and mains behaviour are out of reach, and the models are
  plausible, not calibrated. "Sim-tested" never means "verified on the machine" (AGENTS.md hard rule 7).
- Sim-only code stays behind `GAGGIMATE_SIM` or a new `GM_SIM_*` flag, so the stock envs build as they did (hard rule
  3). `sim/` is upstream's: change it as little as possible, and offer fixes upstream.
- No change to the machine's safety code is made to suit the sim. If the sim needs a hook, it is added beside the
  safety code, not inside it.
- Stage 1 installs packages inside WSL only. Nothing system-wide on Windows.

## 6. Open questions

- Q1: Where do WSL builds run from (the `/mnt/c` worktree or a Linux clone)? Answered in stage 1: `/mnt/c`.
- Q2: Which BlackPill simulator, if any? Stage 3 answers.
- Q3: Does the owner want stage 5 to cover the module's own update over Wi-Fi (SQ-05) once that exists? Owner.

## 7. Log

- 2026-12-08: quest opened at the owner's request. The owner installed WSL2 with Ubuntu. Stages 1 and 2 run in the
  session that opened the quest, and stage 3 runs at the same time in its own session.
- 2026-12-08: stages 1 and 2 done (L-176). The display simulator builds and runs in WSL2 through `scripts/sim.sh`, and
  AGENTS.md makes a test on the PC the default. Stage 3 still running.
