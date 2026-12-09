# SQ-07: Simulate the machine on the PC

| | |
|---|---|
| Status | parked (2026-12-09): stage 4 done; stage 5 waits for the owner, who shelved it (TASKS T-75) |
| Opened | 2026-12-08 |
| Owner at the machine | no. Stage 1 needed the owner at the PC once, to install WSL2 (done 2026-12-08) |
| Touches | tools and docs (stages 1 to 4: `scripts/sim.sh`, Renode models, scripts and tests); stage 5 adds a `display-sim` variant with the real J1 client, behind `GAGGIMATE_SIM` and `GM_SIM_J1`, with T-cards first |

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
  PC. The LVGL UI opens in an SDL2 window, the web UI is served on port 8080 (from Windows, `http://127.0.0.1:8080`;
  L-188), and settings, profiles and history persist under `sim_data/`. VERIFIED (code: `platformio.ini`,
  `[env:display-sim]`; `sim/README.md`).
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

   **Stage 3 chose A** (2026-12-08): see its result below and [SQ-07/stage-3-feasibility.md](SQ-07/stage-3-feasibility.md).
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
  - Build and run `display-sim`. Open the web UI from Windows at `http://127.0.0.1:8080`, and take a screenshot with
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
  stages 4 and 5 rewritten to match. All in `docs/fork/side-quests/SQ-07/`.
- **Result (2026-12-08, done; ran in its own session, landed with stages 1 and 2):** go, with **option A, Renode
  1.17.1**. Full write-up: [SQ-07/stage-3-feasibility.md](SQ-07/stage-3-feasibility.md); the trial files were in
  `SQ-07/renode/` and are now in [`sim-stm32/`](../../../sim-stm32/README.md) (stage 4a).
  - In Renode on Windows the real bootloader starts the real slot A image, unchanged. It passes its hardware check
    with two new sensor models (MAX31855, ADS1015), logs "Initialization done" and trips the 20 s link-loss stop, at
    close to real time (35 s simulated in 46 s). J1 reaches a TCP socket on the PC. VERIFIED (trial).
  - Four of Renode's stock models differ from the chip in ways an update test would hit: the flash sector table and
    write rules (G1), the reset-cause flags (G2), DMA circular mode (G3) and the SysTick clock (G4). Each is fixed by a
    model Renode compiles at load time. No firmware change. VERIFIED (Renode source); DERIVED (fix sizes).
  - Option B loses its one advantage, simplicity, and cannot test the bootloader, flash or an update. Option C is ruled
    out: no STM32F411, and no GPIO, flash, I2C, watchdog or DMA models for its STM32F4 boards.
  - Not tried: Renode in WSL2 (stage 4a).

### Stage 4: BlackPill sim in Renode

- **Needs:** stage 3's go (`SQ-07/stage-3-feasibility.md`). No machine.
- **Do:**
  - Move the stage 3 trial files from `docs/fork/side-quests/SQ-07/renode/` to a new top-level `sim-stm32/` folder (not `sim/`,
    which is upstream's, and not under `ports/stm32/`, which PlatformIO scans for libraries). Run Renode 1.17.1 from the
    Linux portable tarball in WSL2's home folder (no `apt`), with the Windows portable zip as a fallback. One command
    builds both images and starts the sim.
  - Replace four stock models (stage 3, gaps G1 to G4): the flash controller (F411 sector table, erase time, `PG` and
    lock checks, AND-only writes, error injection), the RCC (reset-cause flags, and SysTick following the clock), the IWDG
    (sets `IWDGRSTF`) and the DMA (circular mode). Offer the flash and DMA fixes to Renode upstream.
  - Add the plant: a 100 Hz zero-cross source on PA0, observers on the four outputs, a first-order boiler that feeds the
    MAX31855 model, a pressure model that feeds the ADS1015 model. Plausible, not calibrated.
  - Write Robot Framework tests (`renode-test`) for: boot to "Initialization done"; heat to the setpoint; the 20 s
    link-loss stop; thermal runaway; the fail-safe on a fault and the task-watchdog stall (`GM_STM32_TEST_FAULT` builds);
    the post-mortem report after the watchdog reset.
- **Sessions,** one each and in order (agent days from stage 3, section 7):
  - **4a** Renode in WSL2, the files moved to `sim-stm32/`, one command that builds both images and starts the sim, the
    Windows fallback kept (0.5).
  - **4b** G1 to G4 as models compiled at load time, with a small Robot test each; offer G1 and G3 upstream (2 to 3).
  - **4c** The plant (1.5 to 2).
  - **4d** The safety scenarios as Robot tests (1 to 1.5).
- **Done when:** one command boots the real bootloader and slot image, the simulated boiler reaches the setpoint, each
  safety path trips in a Robot test, and HANDOVER.md says how to run it. No firmware change.
- **Result 4a (2026-12-08, done, L-178):** BENCH on the PC, no machine. The files are in
  [`sim-stm32/`](../../../sim-stm32/README.md) (`run_trial.sh` became `run.sh`), and `scripts/sim.sh stm32` is the entry
  point: `setup`, `build`, `run [--for S] [--j1 PORT] [--monitor PORT]`, `test`, `status`, `stop`.
  - Renode 1.17.1's Linux portable tarball runs in WSL2 Ubuntu 26.04 with no extra packages (.NET bundled, invariant
    globalization). `stm32 setup` downloads it, checks GitHub's SHA-256 and unpacks it in `~/.local/opt`, plus a venv
    `~/.venvs/renode` with `renode-test`'s Python packages (Robot Framework 6.1). Download 4 s, venv 7 s.
  - The images are built by Windows PlatformIO through WSL interop, so they carry the real version
    (`v0.0.0-gac9b8fd-dirty` in this session). A build with nothing to do takes 7 to 20 s, with the PC's load.
  - `bash scripts/sim.sh stm32 run --for 30`, from Git Bash in this worktree, boots the real bootloader and slot A to
    "Initialization done" at 6.376 s virtual and logs the link-loss stop at 27.375 s, the same nanosecond as stage 3 on
    Windows: the sim is deterministic. 43 s in all on a quiet PC (build 8 s, then 30 s virtual in 35 s).
  - Without `--for` it runs until `bash scripts/sim.sh stm32 stop`. With `--j1 3456`, `j1_probe.py` inside WSL got
    the controller's keepalive frames over localhost. `--monitor PORT` answers with the `(blackpill)` prompt.
  - `bash scripts/sim.sh stm32 test` runs the first Robot test (`sim-stm32/tests/boot.robot`): boot, hardware check,
    "Initialization done", nothing for 20 s, then the link-loss stop within 3 s. The log tester counts virtual time,
    so the result does not depend on the PC's load.
  - Speed follows the PC's load: 30 to 35 s virtual in 35 to 44 s on a quiet PC, but 12 s in 82 to 139 s while
    another session compiled. Stage 5 couples Renode to `display-sim` on the wall clock, so it needs a quiet PC or a check of the
    speed first.
  - Found on the way: the host's GNU `nm` prints Thumb functions at the odd symbol value, so the log hooks never fired
    until `run.sh` cleared bit 0 (`arm-none-eabi-nm` on Windows prints the even address). And the MAX31855 model sits
    on no bus (`@ none`), so the monitor cannot reach it by name, despite its source comment. 4c needs it reachable
    to feed it the boiler temperature.
  - The Windows run (stage 3's portable Renode, `sim-stm32/run.sh` from Git Bash) stays as the fallback
    (`sim-stm32/README.md`).
- **Result 4b (2026-12-08, done, L-181):** BENCH on the PC, no machine, no firmware change. The four gaps an update test
  would hit (stage 3, G1 to G4) are closed by C# models that Renode compiles at load time (`sim-stm32/models/`, each
  header says what it changes), but for one check G1 asked for, left open: the lock check on a CPU write to flash while
  the interface is locked (below). Each gap has a Robot suite that drives the real bootloader. `bash scripts/sim.sh stm32
  test` runs six suites, 19 tests: all passed, 115 s on a quiet PC. The sixth, `models.robot`, checks the models' edge
  cases at register level, added after the pull request's review.
  - **G1 flash** (`GaggiF411Flash.cs`, `flash.robot`): the F411's sector table; BSY for the datasheet's typical times in
    virtual time (x32: 250 ms, 550 ms, 1 s by sector size, 16 us a word); CPU writes checked for PG, PSIZE, the 128-bit
    row and write protection, AND-only, with the chip's error flags, but only while the flash interface is unlocked:
    **open:** a CPU write while it is locked lands unchecked, where the chip ignores it and sets PGSERR (checking every
    write made the boot four times slower; the firmware writes flash only with the interface unlocked); fault injection from the monitor; a reset during an
    erase leaves the sector partly erased. The test sends the real slot A image over J1 into a slot full of junk, as the
    module would (BEGIN, 158 DATA chunks, END, from `tests/j1.py`): the bootloader erases sectors 1 to 5 once each, the
    tail past the image reads 0xFF (Renode's stock table left 0x14000-0x1FFFF and 0x30000-0x3FFFF unerased), and the new
    image boots on trial. A write over unerased flash reads back wrong with no flag, and the bootloader refuses the chunk
    (WRITE_FAILED, REASON_PROGRAM); each injected fault reaches it as the matching refusal; a reset halfway through an
    erase leaves the sector half erased and the bootloader back in its update mode.
  - **G2 reset flags** (`GaggiF411Rcc.cs`, `GaggiF411Iwdg.cs`, `reset_flags.robot`, and the software reset in
    `clocks.robot`): power-on gives PORRSTF, PINRSTF and BORRSTF in BKP18R and RMVF clears them; SYSRESETREQ goes from
    the NVIC to the RCC model (SFTRSTF); the watchdog resets through it (IWDGRSTF). With slot A on trial and the CPU halted
    from the monitor after "Initialization done", the watchdog resets the chip after its 2 s, the bootloader hands
    IWDGRSTF and PINRSTF on and writes BOOT_FAILURE (2) into the slot's second boot word.
  - **G3 DMA** (`GaggiF411Dma.cs`, `dma.robot`): circular mode, EN cleared at the end of a normal transfer, a stream
    restarting from its programmed addresses. The update mode receives 12,285 bytes, then a frame across the end of its
    4 KB ring for the third time, and answers it; NDTR matches the ring's write position.
  - **G4 clocks** (in `GaggiF411Rcc.cs`, `clocks.robot`): SYSCLK from CR, PLLCFGR and CFGR, with SysTick, the DWT and the
    CPU's instruction rate following HCLK: 16 MHz out of reset, 25 MHz in the update mode, 96 MHz in the application. The
    update mode gives up and resets 30.0001 s of virtual time after it starts, the same in every run (it took 7.8 s with
    stage 3's fixed SysTick).
  - `sim-stm32/blackpill_f411ce.repl` is now the whole F411 description: a platform file cannot replace an entry it takes
    with `using` (Renode's parser allows one declaration per name across the whole hierarchy), so it follows Renode's
    `stm32f4.repl` and drops what the F411 lacks. The CPU's rate now follows the clock, so the boot timeline moved:
    "Initialization done" at 6.389 s virtual (6.376 s before), the link-loss stop at 27.389 s.
  - Speed: routing every data read from flash through the bus (needed to see CPU writes) made the boot four times slower
    (30 s virtual in 202 s, against 51 s). The flash pages go through the bus only while the flash interface is unlocked,
    the only time the chip takes a write, which brings the speed back; a CPU write while it is locked lands unchecked
    (sim-stm32/README.md, known gaps).
  - Found on the way: Renode's `stm32f4.repl` downloads an SVD file at every load with no time limit, and one load hung on
    it; `run.sh` now fetches it once, checks a pinned SHA-256 and keeps it. The application clears BKP18R and BKP19R as soon
    as it has read them (`stm32_postmortem.cpp`), and the log tester's pause lands at the end of a quantum or not at all
    if the line was already logged: a first version of the watchdog test that read BKP18R after a pause failed in a full
    run and passed alone. The hooks now log `RCC_CSR` at the bootloader's first instruction, BKP18R/BKP19R at the
    application's and the virtual time on every line, and the tests take values and times from those lines. J1 bytes sent before
    the update mode has started USART2 and its DMA are lost, as on the chip; the tests wait 10 ms.
  - Offered upstream, not sent (the owner decides): the stock flash controller's sector-table fix and the DMA's circular
    mode, as patches against renode-infrastructure `137582ff` with issue texts in `sim-stm32/upstream/`.

- **Result 4c (2026-12-08, done, L-193):** BENCH on the PC, no machine, no firmware change. The machine around the board
  is a plant model and the module is a stand-in on J1; `bash scripts/sim.sh stm32 test` runs seven suites, 22 tests.
  - **Zero-cross:** the plant (`sim-stm32/models/GaggiPlant.cs`, `gpioPortA.plant`) pulls PA0 low for 1 ms at each
    zero-cross of 50 Hz mains. 4b's open question is closed: PA0 still reaches EXTI0, since a later platform entry for a
    pin adds destinations rather than replacing the earlier ones (DERIVED from the count). The controller's start-up count
    reports `Detected ZC frequency: 100Hz` and divides down to 50 Hz, as on the machine at a power-on on mains (L-180).
    `MainsHz 0` is a machine without mains.
  - **Outputs:** heater SSR1 (PA15), pump gate (PA1), valve (PC13) and alt relay SSR2 (PA8), all active high
    (`GaggiuinoV3Outputs.h`), go into the plant, which logs each change with the virtual time. PSM switches the pump's
    gate at every second zero-cross, so the pump is logged as on, and as off with its duty once the gate has stayed low
    for 2.5 s (at 1 % PSM leaves it low for 1.98 s between pulses).
  - **Boiler:** first order: 1360 W heater, about 920 J/K (the 1.48 C/s rise of L-167), 0.8 K/W to the room (about 7 %
    output to hold, L-167), cooled by the water drawn through the valve. It sets the MAX31855 model's temperature, which
    is now reachable as `gpioPortA.max31855` (registered on port A instead of `@ none`).
  - **Pressure:** a vibration pump whose flow falls with pressure (the owner's 10.2 and 5.5 ml/s at 1 and 9 bar), a puck
    (2 ml/s at 9 bar) behind the valve, a 12 bar over-pressure valve and 1 ml/bar of compliance; it sets the transducer's
    0.5 to 4.5 V on the ADS1015 model's AIN0. The constants sit in one commented block at the top of the model.
  - **The module:** `sim-stm32/tests/module.py` runs inside Renode on its virtual clock: keepalives and the link
    handshake, frame ids and ACKs with one frame in flight, a ping every 2 s, the display's default gains and the outputs'
    state at link up, sent again as the display's `Controller.cpp` does. `run.sh --heat SETPOINT` (and `sim.sh stm32 run
    --heat`) starts it; monitor commands set the setpoint, pump, valve and stop the pings.
  - **Found:** the controller's J1 link comes up at 5.3 s, but it registers its command handlers only at "Initialization
    done", 6.39 s, after the pump's one-second zero-cross count; the gains and setpoint sent at link up are dropped
    without a word. The display covers it by sending its configuration again every second for 8 s and its whole state
    after 5 s, so the stand-in does the same, and the heater comes on at 10.3 s. On the machine this costs nothing while
    the display keeps re-sending (DERIVED). And a C# model that does not compile, or any script error, makes Renode wait
    silently until the time limit (`sim-stm32/README.md`, known gaps; T-64). After the link-loss stop the controller
    keeps reporting `heater 100 %` to the module while the pin is off: it reports the last PID output (T-65).
  - **`plant.robot`:** the count is 99 to 101 Hz; with a 93 C setpoint the boiler reaches 92.5 C 65 s after the heater comes on, peaks at
    95.6 C (+2.6 C) and holds within 1 C under and 3 C over for a minute, the heater at 4 % at the end, and the controller's
    reports over J1 follow the plant; with the heater on, the valve open and the pump at half power, the outputs stay on
    for 20 s after the stand-in stops pinging and go off with the link-loss stop 21.04 s after the last command (heater and valve in the same millisecond as the stop's log line, the pump's gate at once, logged off 2.5 s later), and the controller reports
    error 5 once the link is back. `bash scripts/sim.sh stm32 test` passed in full on master `c01290b` (21 min on a busy PC) and twice in a row on master `b1cea61` after the rebase (7 min each); `plant.robot` passed again after master `0f1e5a9` was merged in and the review's fixes (no heating without mains, a settable pressure), and all 8 suites, 29 tests with T-61's `fault_traps.robot`, passed after master `ece3c3b` (T-61's fault traps) was merged in.
  - Not modelled: a lag between element, water and thermocouple (the machine has about 9 s, L-167), the water tank,
    steam, a puck that changes during a shot, the scale; the stand-in has no Wi-Fi, web UI, profiles or brew process.

- **Result 4d (2026-12-09, done, T-86, L-T86-1):** BENCH on the PC, no machine, no firmware change. The safety paths of
  AGENTS.md hard rule 1 trip in Robot tests with the outputs on: `sim-stm32/tests/safety.robot`, four tests;
  `bash scripts/sim.sh stm32 test` runs eleven suites, 38 tests (with T-37's `followup.robot` and T-76's
  `refusals.robot`). Each test switches the heater, the valve and the pump on through the module stand-in, breaks
  something, and takes the times from the plant's and the hooks' log lines. Which suite covers which path, and what the
  sim cannot reach: `sim-stm32/README.md`, "Safety paths".
  - **Overlap checked first:** `boot.robot` and `plant.robot` already had the 20 s link-loss stop, and T-61's
    `fault_traps.robot` the fault traps and their post-mortem records, without the outputs. 4d adds what was missing:
    the thermal-runaway stop, the outputs at a fault, the task-watchdog stall, and the post-mortem report as the module
    gets it.
  - **Thermocouple open circuit** (`gpioPortA.max31855 Fault 1`, at full power with the valve open and the pump at half
    power): the controller reads every 250 ms and carries on while fewer than 10 of its last 20 reads failed. The heater
    went off 2.250 s after the first failed read (the 10th failure), the thermal-runaway stop came 2.500 s after it,
    with the valve closed at the same instant in the log, the module heard error 4, and the pump's gate had no pulse
    after the stop.
  - **Boiler past 170 C:** the plant got a heater relay that welds shut (`gpioPortA.plant HeaterStuckOn`, new): the
    boiler heats at full power whatever PA15 says. From 160 C, with the controller's own heater output off (above the
    setpoint) and the pump at half power, the stop came at the first filtered reading over `MAX_SAFE_TEMP`, 170.02 C,
    about 10 s later; the pump went off and the module heard error 4. The boiler went on heating, as it would on the
    machine: no software reaches past a welded relay.
  - **Both runaway stops hold:** with the cause gone (the fault cleared, the boiler set to 90 C) and the stand-in
    sending its whole state again, nothing came on for 15 s, and the thermocouple task went on reporting the failure
    until a restart.
  - **Fail-safe at a fault** (the test-fault image, a null-pointer read 10 s after boot): heater off and valve closed at
    the same instant in the log as the MemManage handler's first instruction, the pump's gate low from then on, the
    watchdog's reset 1.999 s later with IWDGRSTF, and nothing on through the next boot (5 s past "Initialization done";
    the stand-in sent only keepalives after the stop).
  - **Task-watchdog stall** (test-fault kind 2, the loop task blocks at its first pass after 10 s): the heater and pump
    tasks ran on, so the outputs stayed on until the supervisor's stop at 12.222 s of uptime; the stop turned them off
    at the same instant in the log, the watchdog reset the chip 1.900 s later, and the record held reason 11, task 0
    (loop), IPSR 0. `run.sh`'s hook now also logs the record's DETAIL and UPMS words.
  - **Post-mortem report after the watchdog reset:** the stand-in subscribes to the controller's log over J1 as the
    module's `ControllerLog` does (`module_log 1`, new). Right after the link came back the next boot sent it
    `[5322][I][boot] reset=iwdg,pin csr=0x24000000` and `[5322][E][boot] stop=task-stall code=11 count=1 boots=1
    upms=12222 ipsr=0 task=loop at=0x08010750`.
  - **Found, a gap in the firmware, not the sim:** nothing checks that the boiler warms while the heater is on. With the
    heater at full power and no heat reaching the boiler (`gpioPortA.plant MainsHz 0` after the heater came on, standing
    in for an element or a thermal fuse that has failed open), the controller kept the heater at 100 % for three minutes
    with no error; a thermocouple that comes off the boiler but still reads would do the same (DERIVED from the code:
    the only runaway checks are the failed-read count and 170 C). A fork review found the same gap the same day, and
    pull request 49 (card T-77 there, open on 2026-12-09) adds a check with its own sim test (`heater_rise.robot`), a
    safety-path change for the owner. T-84 proposes test-fault kinds for the other control tasks: only the loop task can
    be stalled on purpose today, and it is the one that holds no output.
  - `bash scripts/sim.sh stm32 test` passed in full twice in a row on `be7e01b` (master `27c5b99` with this change), 10
    suites and 36 tests each time (the second run without a rebuild); before that rebase, twice on `931ed37` with 9
    suites and 33 tests. The rebase onto master `38bbe0e` (T-74's one file per ledger entry and card) changed no file
    the BlackPill sim builds or runs: display envs and docs only. The local CodeRabbit review's one finding (keep every
    output line after a stop for the final check) is fixed.
  - The shared helpers moved to `tests/common.resource` (setting up the plant, the plant summary, the record's fields);
    `plant.robot` and `fault_traps.robot` use them unchanged.
- **Stage 4 wrap-up (2026-12-09).** Stage 4 is done: one command builds the real bootloader and slot image and boots
  them in Renode (`bash scripts/sim.sh stm32 run`, `--heat 93` with the module stand-in), the simulated boiler reaches
  its setpoint, and each safety path the firmware has trips in a Robot test, with no firmware change.
  - **What the sim covers:** the boot and the boot check; a controller update into slot A over J1 by the real
    bootloader, with flash faults and a reset mid-erase; reset flags, the watchdog, the DMA ring and the clocks as an
    update needs them; the zero-cross, heating to the setpoint and holding it; and the safety paths: the thermal-runaway
    stop, the link-loss stop, the fail-safe at a fault, the task watchdog, the post-mortem record and its report.
  - **What stays with the machine:** anything electrical or on mains (the SSRs, the triac, the zero-cross circuit, real
    sensors and their noise); timing below a millisecond, flash read stalls and the LSI's spread (the watchdog's 2 s is
    1.4 to 3.8 s on the chip); the bus-error fault; USB; the module's own firmware on J1 (the stand-in speaks the
    protocol only); the calibrated thermal and pressure response; and every fail-safe entry and task stall that has no
    test-fault kind (`sim-stm32/README.md`, "Safety paths"). "Sim-tested" is not "verified on the machine" (hard rule
    7).
  - **SQ-07 pauses here** until the owner revives stage 5, which the owner shelved on 2026-12-09 (TASKS T-75).

### Stage 5: The whole machine

- **Shelved** 2026-12-09 by the owner, after stage 4: card [T-75](../tasks/T-75.md) and
  [SHELVED.md](../SHELVED.md) section 4 say how to revive it. Nothing below has started.
- **Needs:** stages 1 and 4. Firmware build changes, so each session gets a T-card in TASKS.md first (side-quest rule 4).
- **Do:**
  - Add a `display-sim` env (new files, flag `GM_SIM_J1` beside `GAGGIMATE_SIM`) that builds the real J1 client and
    transport on a host serial port: a TCP client or a PTY to Renode's USART2. Add `GM_REMOTE_LOG` and
    `GM_CONTROLLER_SLOTS`, with the slot A and B images embedded for the host.
  - Run: a brew; a link drop; the controller log and console over the sim's web server; a controller update through the
    module (SQ-02); an update cut off part-way (socket closed mid-transfer, a reset during an erase, a corrupt chunk); a
    revert after three failed trials of a slot image that stalls; and an update while the newest slot is still on trial,
    which must switch back to the confirmed slot first and then send into the trial's slot (T-58; the bench cannot stage
    it, T-54).
- **Sessions,** one each and in order: **5a** the `display-sim` env with the real J1 client (1.5 to 2); **5b**
  `GM_CONTROLLER_SLOTS` and `GM_REMOTE_LOG` in the sim (1); **5c** the scenarios (2 to 3); **5d** one command for the
  whole machine, and the docs (0.5).
- **Done when:** each of those runs on the PC from one command, as Robot tests where possible, and AGENTS.md says which
  claims a sim run supports ("sim-tested", not "verified on the machine"). Limits that stay with the machine: microsecond
  timing, flash read stalls during an erase, electrical faults and mains.

## 5. Risks and limits

- A sim is not the machine. Timing, electrical faults and mains behaviour are out of reach, and the models are
  plausible, not calibrated. "Sim-tested" never means "verified on the machine" (AGENTS.md hard rule 7).
- Sim-only code stays behind `GAGGIMATE_SIM` or a new `GM_SIM_*` flag, so the stock envs build as they did (hard rule
  3). `sim/` is upstream's: change it as little as possible, and offer fixes upstream.
- No change to the machine's safety code is made to suit the sim. If the sim needs a hook, it is added beside the
  safety code, not inside it.
- Stage 1 installs packages inside WSL only. Nothing system-wide on Windows.

## 6. Open questions

- Q1: Where do WSL builds run from (the `/mnt/c` worktree or a Linux clone)? Answered in stage 1: `/mnt/c`. Changed
  by T-62: a copy on the Linux disk, synced before each build (L-192).
- Q2: Which BlackPill simulator, if any? Answered in stage 3: Renode (option A).
- Q3: Does the owner want stage 5 to cover the module's own update over Wi-Fi (SQ-05) once that exists? Owner.

## 7. Log

- 2026-12-08: quest opened at the owner's request. The owner installed WSL2 with Ubuntu. Stages 1 and 2 run in the
  session that opened the quest, and stage 3 runs at the same time in its own session.
- 2026-12-08: stages 1 and 2 done (L-176). The display simulator builds and runs in WSL2 through `scripts/sim.sh`, and
  AGENTS.md makes a test on the PC the default. Stage 3 still running.
- 2026-12-08: stage 3 done in its own session: go, with Renode. The quest was renumbered from SQ-06 to SQ-07 when it
  landed, because another quest took SQ-06 on master the same afternoon. Stages 1 to 3 landed on master together, and
  the owner asked for stage 4 to start; 4a runs in its own session.
- 2026-12-08: stage 4a done in its own session (L-178). The BlackPill sim runs in Renode inside WSL2 from
  `bash scripts/sim.sh stm32 run`, and `stm32 test` runs the first Robot test (boot and the link-loss stop). Next: 4b,
  the four replacement models.
- 2026-12-08: stage 4b done in its own session (L-181). Models of the F411's flash interface, RCC (reset flags and
  clocks), watchdog and DMA replace Renode's stock ones, and five Robot suites drive the real bootloader, including a whole
  install over J1. The Renode fixes wait in `sim-stm32/upstream/` for the owner. Next: 4c, the plant.
- 2026-12-08: stage 4c done in its own session (L-193). A plant model gives the simulated BlackPill the zero-cross, its
  four outputs, a boiler and a pump circuit, and a stand-in for the module on J1 makes the real controller heat the
  boiler to its setpoint and hold it (`bash scripts/sim.sh stm32 run --heat 93`). Next: 4d, the safety scenarios.
- 2026-12-09: T-85, outside the stages, builds on stage 1: `bash scripts/sim.sh test` runs black-box tests of the display
  firmware in `display-sim`, on the fork and (`--upstream`) on upstream's firmware, and CI builds and tests the simulator
  (job `sim`; L-T85-1).
- 2026-12-09: stage 4d done in its own session (L-T86-1), which closes stage 4. `safety.robot` trips the thermal-runaway
  stop (a thermocouple reading open circuit, a boiler past 170 C), the fail-safe at a fault and the task watchdog with
  the outputs on, and checks the post-mortem report the module gets after the watchdog's reset. Found: nothing in the
  firmware on master checks that the boiler warms while the heater is on (pull request 49 (card T-77 there, open on
  2026-12-09) adds a check). The owner has shelved stage 5 (T-75), so SQ-07 pauses here until the owner revives it.
