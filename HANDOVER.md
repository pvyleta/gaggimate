# HANDOVER: GaggiMate on the Gaggiuino PCB v3

Read this first. It tells you the goal, where the work stands and what to do next. Evidence
is in [LEDGER.md](LEDGER.md), the roadmap in [PLAN.md](PLAN.md), the agent work queue in
[TASKS.md](TASKS.md), the controller build in [STM32-PORT.md](STM32-PORT.md), ideas set aside
in [SHELVED.md](SHELVED.md).

Rewritten 2026-12-06, when the owner narrowed the goal (D-11) and the docs were cleaned up
to match. Updated 2026-12-07 after the first mains use, SQ-03 stage 1, T-26 profile wattage, the T-27 autotune fix, the
SQ-02 stage 0 design, and the flash of both boards at `86e934a` that verified SQ-03 and T-27 on mains (L-167). Updated
again 2026-12-07 after the SQ-02 stage 1 firmware (T-30, run on the board off mains the same evening; L-168), and 2026-12-08
after the SQ-02 stage 2 firmware (T-31, built and host-tested, not flashed; L-169), and 2026-12-08 after the SQ-02 stage 3
bench (T-32, L-171): the module now updates the BlackPill over J1, and both boards run `8edc163`. Updated 2026-12-08 for T-35
(L-173, built and host-tested; bench deferred until SQ-05): the module updates the controller before it applies the startup
mode. Updated 2026-12-08 for SQ-05 stage 0: the module will update over Wi-Fi from releases on the fork, as upstream's does
(D-17, which replaces D-14); next is T-34. Updated 2026-12-08 evening for SQ-05 stage 2 (L-179): the first release,
`v1.10.0-gaggifree1`, is published and installed on the module over Wi-Fi; at the first power-on on mains the module
updated the BlackPill before Brew (L-180), then restarted three times in its first minute (T-57, cause unknown). Updated 2026-12-08 for SQ-07 stages 1 to 3 (L-176): upstream's display
simulator runs on the PC in WSL2 (`scripts/sim.sh`), AGENTS.md (Testing) makes a test on the PC the default for new
features, and the BlackPill's real images run in Renode. Updated 2026-12-08 for T-38 (L-175): the fork has CI on
GitHub.
Updated 2026-12-08 for T-34 (SQ-05 stage 1, L-174, L-177): `scripts/release_fork.sh` builds and checks the
controller inside the module image, carries the ST-Link images and publishes nightlies; nothing is tagged or published
yet, and next is SQ-05 stage 2.
Updated 2026-12-08 for SQ-07 stage 4a (L-178): the BlackPill sim runs in Renode inside WSL2 from
`bash scripts/sim.sh stm32 run`, with a first Robot test (`stm32 test`).
Updated 2026-12-08 for SQ-07 stage 4b (L-181): the sim's flash, reset flags, watchdog, DMA and clocks now behave like the
chip's for an update. `stm32 test` runs six suites: five drive the real bootloader, including a whole install over J1, and
`models.robot` checks the models' edge cases through register accesses from the monitor, not through the firmware.
Updated 2026-12-08 for SQ-07 stage 4c (L-193): the sim has the machine around the board (a plant model: zero-cross,
outputs, boiler, pump circuit) and a stand-in for the module on J1, so the real controller heats the simulated boiler
(`bash scripts/sim.sh stm32 run --heat 93`); `stm32 test` runs seven suites.
Updated 2026-12-08 for T-39 (L-183): changes land only through pull requests, behind a merge gate (section 2, "How
changes land").
Updated 2026-12-08 for T-61 (L-186): the controller turns null-pointer reads, integer division by zero, calls into RAM and stack
overflows into faults that end in the fail-safe stop (MPU guards, the division trap, STM32-PORT.md section 14). Built,
host-tested and sim-tested; not flashed, the bench steps are in TASKS T-61.
Updated 2026-12-09 for T-77 (L-198): the controller stops a heater that runs at 90 % or more while the boiler's reading
does not rise 3 C in 30 s (STM32-PORT.md section 15), and the docs now say what each temperature cut-off does. Built and
host-tested; not on the machine (a safety path: only once the owner agrees), the bench steps are in TASKS T-77.

## 1. In three sentences

The owner has an official Gaggiuino PCB v3 with a socketed STM32F411 BlackPill (from the
official Gaggiuino distribution) and a generic ESP32-S3 N16R8 headless module on J1, and wants GaggiMate on
it as a **drop-in software swap: no cable or hardware changes**. The BlackPill runs
GaggiMate's controller through an STM32 port (`env:controller-stm32-blackpill`), and the
module runs GaggiMate's headless display firmware with its existing pins
(`env:display-headless-n16r8`), linked over the existing J1 cable. **Both boards now run
GaggiMate on the owner's machine and passed their bench checks with mains unplugged (T-12, T-13,
LEDGER L-155, L-157). The owner has since run the machine on mains and it works (L-159); the staged
mains tests (T-14) and the SD card (T-21) are deferred.** **Since 2026-12-08 the BlackPill runs bootloader v2 with two
slots, and the module brings it to the controller build it carries at each start (SQ-02, T-32, L-171): to update the
controller, build the module after `scripts/build_controller_images.sh` and flash the module over USB (RELEASES.md section 1).
Both boards run the first fork release, `v1.10.0-gaggifree1` (L-180).** **Both boards ran `86e934a` from 2026-12-07: the controller log is read over
Wi-Fi with no cable (SQ-03), and PID Autotune completes on mains (T-27, L-167). Maintenance continues as in section 5.**

## 2. State of the repo

| Item | State |
|---|---|
| Fork | Under the owner's GitHub account (see `git remote -v`), **public**, forked from `jniebuhr/gaggimate`. Anything pushed is public. |
| Local clone | `%USERPROFILE%\pvyleta\gaggimate` (outside OneDrive). Shallow. Remotes: `origin` = the fork, `upstream` = `jniebuhr/gaggimate`. |
| Active branch | `master`, since 2026-12-07 (LEDGER D-13). Before that the work was on `stm32-blackpill-spike`; `master` was fast-forwarded to it, so the history is the same, and Claude session worktrees, which start from `master`, now have the port. **Pushed to `origin` on 2026-12-07 at the owner's request, and again on 2026-12-08 for T-38** (Actions were off until then; see CI below). On top of the shared history (`d3f1058`): `8904bfa` the STM32 build, `afa97d9` the headless module env (D-10), `45abf1a` the STM32 build as the only V3 target, `ba6627a` the docs cleanup, the TASKS.md commit, one commit per card T-01 to T-18, then `cdab72d` (bench records T-10 to T-13, ST-Link upload), `64c2829` (T-20 fix), `c71fee2` (T-19) and the commit that adds this update and `scripts/bench/`. The main checkout includes T-26 at `f2e3de1`, followed by the T-27 fix and its tests/docs on `master`. The fix has not been flashed. |
| How changes land (T-39, 2026-12-08, D-15) | **Only through pull requests, docs included.** Branch from `origin/master`, push, `gh pr create` from the template, `gh pr merge --auto --squash` (an upstream merge: `--merge`, UPSTREAM.md, D-20), answer every review comment; then fast-forward the main checkout to `origin/master`. Nobody pushes `master`; tags, releases and flashing need the owner's word. A ruleset requires `ci-gate`, `claude-review`, the SonarQube Cloud gate, `CodeQL`, one approving review (in practice the Claude review's, which replaced CodeRabbit on 2026-12-09, D-21) and resolved conversations. A commit that landed on the local `master` goes through a branch and a PR. Details: AGENTS.md, Git workflow. |
| Commits | One card at a time (TASKS.md protocol), conventional messages. Other sessions may share the main checkout: check `git status` for someone else's uncommitted work, and stage only your own hunks. |
| CI (T-38, 2026-12-08, L-175) | **The fork has CI on GitHub.** `.github/workflows/fork-ci.yml` runs on every pull request and on pushes to `master`; **`ci-gate` is the one job to look at**. It builds the STM32 envs and the module, compares the stock `controller` with the PR's base (label `stock-binary-changed` to allow a difference), runs every host test and, when `web/` changed, the web checks. `format` and `cppcheck` only report, until T-42; `doc-refs` blocks an ID the docs do not define (D-18, 2026-12-08). `sonar` scans for SonarQube Cloud. CodeQL default setup is on. Upstream's `check.yml` and `ota-testbench.yml` also run; its three publishing workflows are disabled. What merging requires: the row above. |
| Last recorded on hardware | **2026-12-08 evening, SQ-05 stages 2 and 3 (L-179, L-180), on mains: both boards run the first fork release `v1.10.0-gaggifree1` (`ca76738`). The module installed it over Wi-Fi from GitHub; at the first power-on on mains it updated the BlackPill (slot A, seq 6, confirmed after 63 s) before applying Brew (T-35). Open: the module restarted three times in that first minute, cause unknown (T-57).** Before that, **2026-12-08 evening, SQ-05 stage 2 (L-179), off mains: the module took the release over Wi-Fi; the BlackPill had no power without the ST-Link.** Before that, **2026-12-08, T-32 bench (L-171), off mains: bootloader v2 (`7c487d7`); slot B `8edc163` (seq 5, confirmed) running, slot A `7c487d7` (confirmed, activation seq 3) as the fallback; module `display-headless-n16r8` at `8edc163` with the `8edc163` slot builds, web UI rebuilt (786,424 B). Both report `v0.0.0-g8edc163`.** The module was flashed over COM3 with J1 connected. The owner's `startupMode` is Brew; the machine was left in Standby. Before that: **2026-12-07, evening: the BlackPill runs bootloader v1 (`stm32-bootloader`) and slot A (`controller-stm32-blackpill-a`) at `4966f5a`, stamp `v0.0.0-g4966f5a`, confirmed**, flashed by the agent over the ST-Link off mains during the T-30 bench (L-168); the module is still at `86e934a`. Before that: **2026-12-07, both boards at `86e934a`** (stamp `v1.10.0-gaggifree1-7-g86e934a`), built in a clean worktree with the web UI rebuilt, flashed with mains unplugged: the BlackPill over the ST-Link, the module over COM3 (L-167). This includes T-25 (log over J1 and Wi-Fi), T-26 and T-27. Autotune gains saved on the module: `30.056,0.334,138.830,0.735`. Before that: controller `c71fee2`, flashed 2026-12-06 at 22:48; module `display-headless-n16r8` with the T-20 fix (flashed 23:06), settings Pressure Sensor Rating 12 and SSR2 None, access point `GaggiMate` (the password is on the module's first-boot log and in the web UI, not in the repo). The owner ran the closed machine on mains (L-159) and again after the 2026-12-07 flash, with the ST-Link and the module's USB unplugged and J1 connected. |
| Shelved branches | Local only: `shelved/redpill-adapter` (`d3f1058`) and `shelved/square-display` (`3366b74`). See SHELVED.md. |
| Other branches | `gaggiuino-v3-port` (= `shelved/square-display`, checked out in the worktree `.worktrees/display`); `origin/gaggiuino-v3-port` is at `d3f1058`. Upstream's `master` was at `459b16f` when the port moved onto ours; take its changes by [UPSTREAM.md](UPSTREAM.md) (merged up to `27fe64d` on 2026-12-08). `stm32-blackpill-spike`, the old name of the work, was deleted locally and on `origin` on 2026-12-07 at the owner's request; every commit of it is on `master`. |
<<<<<<< HEAD
| Firmware changes | All behind build flags; the stock `controller` binary is byte-identical to the baseline (735,153 B). Controller: `GAGGIUINO_V3_STM32` in `ControllerConfig.h`, fixed board selection with a hardware check (`detectBoard()`, `GaggiuinoV3Check.cpp`, `BoardCheck.h`), ADS1015 option in `ADSAdc` (`-DGM_ADC_ADS1015`), the shim library `ports/stm32/stm32_compat`, `scripts/stm32_sources.py`, a FreeRTOS start-up in `src/controller/main.cpp`, a fail-safe that drives the outputs off in every fault path (`src/controller/stm32_failsafe.cpp`, `GaggiuinoV3Outputs.h`, T-04), a task watchdog: loop, heater, thermocouple, ADC and pump tasks mark themselves alive and a top-priority supervisor reloads `IWatchdog` only while all marks are fresh (`src/controller/stm32_task_watchdog.cpp`, `ports/stm32/stm32_compat/src/gm_task_watchdog{,_logic}.h`, guarded marks in four peripheral task loops, T-05, L-147), bring-up diagnostics behind `GM_STM32_DIAG` (on in the env): a priority-0 task logs every task's stack margin, the heap, the main stack, ADC timing and the watchdog's mark gaps over USB CDC every 10 s and never waits for the host (`src/controller/stm32_diag.cpp`, `gm_diag{,_logic}.h`, T-06, L-148), and a log that never waits for the host either: `gm_log` and the diagnostics write through `gm_usb_try_write()`, which queues a line only if the whole line fits the USB queue (4 packets) and otherwise drops and counts it (`esp_compat.cpp`, `gm_usb_log{,_logic}.h`, T-17, L-149), and the T-07 cleanups: the UART OTA receiver is replaced by one that only refuses, with the same answers and no task, queue or buffers (`UartOtaReceiverStm32.cpp`, `UartOtaRefusal.h`, `scripts/stm32_sources.py`, L-150), an exact-typed `Wire1.begin` in the shim, and the `USB_*_STRING` flags the core reads, and a fault post-mortem (T-15, L-151, L-152): after the outputs are off every stop writes why it stopped (reason, IPSR, stacked PC/LR or caller, fault status registers, stalled task) into the RTC backup registers, `setup()` reads and clears it and the RCC reset flags, and a priority-0 task `postmortem` reports both each time a terminal opens the port (`src/controller/stm32_postmortem.cpp`, `gm_postmortem{,_logic}.h`); the 32 unused interrupt vectors are aliases of the stop; `-DGM_STM32_TEST_FAULT=1`/`=2` (off by default) faults on purpose for T-12, and a paced `S` status dump (T-18, L-153): the dump's lines go into a 2 KB backlog (`gm_log_burst_*`, `esp_compat.cpp`, `gm_log_backlog_logic.h`, two guarded calls in `GaggiMateController::handleSerialCommand`) and the loop task sends as many whole lines as the USB queue takes after each pass. Display: `GM_HEADLESS_*_PIN` flags in `HeadlessDriver.h`; `GM_OTA_RELEASE_URL`, `GM_OTA_DISPLAY_FIRMWARE`, `GM_OTA_DISPLAY_FILESYSTEM` (`WebUIPlugin.h`) and `GM_OTA_NO_CONTROLLER_UPDATE` (`GitHubOTA.h`) for the update path (T-02, L-145; the stock `display-headless-8m` binary is unchanged). SQ-03 / T-25 (2026-12-07, on the machine since the same day, L-167): behind `-DGM_REMOTE_LOG` in `controller-stm32-blackpill` and `display-headless-n16r8` only, the controller's log and serial console also travel over J1 as channel 2 (`UartLog.h`); the controller keeps a 4 KB ring of lines (`src/controller/stm32_remote_log.cpp`, `gm_remote_log{,_logic}.h`) fed by `gm_log`, the diagnostics and the post-mortem report, and the module keeps 32 KB in PSRAM and serves `GET /api/controller/log` and `POST /api/controller/console` (`src/display/core/ControllerLog.cpp`, `LogTextRing.h`, `WebUIPlugin`); the facades gained `uartTransport()`, `uartPort()` and `onPumpPass()` behind the same flag. T-27 (2026-12-07, verified on mains the same day, L-167): `Heater::loopAutotune()` additionally marks `TASK_HEATER` at each approximately 1 s control-cycle boundary so the T-05 watchdog survives the heater-off baseline and the full-power tune; watchdog timeouts and fail-safe behavior are unchanged (L-163). SQ-02 stage 1 / T-30 (2026-12-07, built and host-tested, not flashed, L-168, STM32-PORT.md 13.15): a bootloader of our own in sector 0 (`env:stm32-bootloader`, `src/stm32_bootloader/`, no framework) and two slot builds of the controller (`controller-stm32-blackpill-a` and `-b`, behind `-DGM_STM32_SLOTS`), with the shared slot logic in `gm_slots_logic.h` and `gm_boot_outputs.h`, `slot.bin` and the ST-Link upload in `scripts/stm32_slot_image.py` and `scripts/gm_slot_header.py`, the confirm after 60 s in `src/controller/stm32_slots.cpp` and `GaggiMateController::slotConfirmReady()`, and the reset cause through BKP18R in `stm32_postmortem.cpp`. `controller-stm32-blackpill` builds as before; since the T-30 bench the board runs the bootloader and slot A, so flash `controller-stm32-blackpill-a`, and `controller-stm32-blackpill` only to remove the bootloader. SQ-02 stage 2 / T-31 (2026-12-08, built and host-tested, not flashed, L-169, STM32-PORT.md 13.16): bootloader v2 takes updates over J1 (`src/stm32_bootloader/boot_update.cpp`; pure logic in `gm_boot_link_logic.h`, `gm_boot_receiver_logic.h`, `gm_md5.h`, `gm_slots_ota.h`) and drives PA2 to the UART's idle level from boot; the shared `INFO`/`ACTIVATE` protocol is `lib/NanoPbComm/src/uart/UartOtaSlots.h`; the slot builds answer `INFO` and hand `BEGIN` and `ACTIVATE` to the bootloader when the machine is idle (`UartOtaReceiverStm32.cpp`, `gm_slots_info()`, `GaggiMateController::slotEnterUpdate()`); the module carries both slot builds (`scripts/build_controller_images.sh`, `scripts/embed_controller_images{,_pre}.py`, git-ignored `src/display/controllerimages/`) and updates the controller at start (`src/display/core/ControllerSlots.cpp`, `-DGM_CONTROLLER_SLOTS` in `display-headless-n16r8` only). Benched on the machine by T-32 (2026-12-08, L-171, STM32-PORT.md 13.17), which added `-DGM_STM32_TEST_FAULT_EVERY_BOOT` (test builds only: the T-12 test fault at every boot, for a crash loop). T-35 (2026-12-08, L-173, STM32-PORT.md 13.18), module only, behind `GM_CONTROLLER_SLOTS`: the startup mode and the auto-wakeup's Brew wait in Standby until the start-up check has decided, for at most 60 s (`ControllerSlots::holdMode()` and `loop()`, `StartupModeHold.h`, one guarded block each in `Controller::onSystemInfo()`, `AutoWakeupPlugin` and `src/display/main.cpp`), and the rejection notes count the rejecting crash (`gm_uart_ota::failedTrials()`). T-61 (2026-12-08, L-186, STM32-PORT.md section 14), every STM32 build, no flag: `gm_fault_traps_enable()` in `setup()` (`src/controller/stm32_fault_traps.cpp`, `gm_fault_traps{,_logic}.h`) sets `VTOR`, `CCR.DIV_0_TRP`, the MemManage, BusFault and UsageFault vectors, and four MPU regions: SRAM execute-never, no access below 0x08000000 (null pointers), 32 B guards at the bottom of the main stack and of the running task's stack (moved by `traceTASK_SWITCHED_IN()`); the 64-bit division's `__aeabi_ldiv0` traps too; the stop turns the MPU off after the outputs and records `guard=<stack>`; the diagnostics measure stacks above the guards; test faults `=3` to `=8`. Not flashed. T-77 (2026-12-09, L-198, STM32-PORT.md section 15), behind `-DGM_HEATER_RISE_GUARD` in `controller-stm32-blackpill` and its slot builds: `GaggiMateController::checkHeaterRise()`, called on the loop task after each `loop()` (`src/controller/main.cpp`) and placed at the end of `GaggiMateController.cpp` and of the class, feeds `heater_rise_guard::Guard` (`HeaterRiseGuard.h`, pure); with the heater on at 90 % or more, no pump power, the brew valve closed and the reading between 0 and 95 C, the reading must rise 3 C within 30 s, or `thermalRunawayShutdown()` runs; while that error is latched, `holdRunawayLatch()` stops again any output a racing command switched back on. Not on the machine. |
| Builds (2026-12-06) | `controller-stm32-blackpill` 157,028 B flash / 24,460 B RAM with T-19 (157,012 B before; with the T-04 fail-safe, the T-05 task watchdog, the T-06 diagnostics, the T-17 non-blocking log, the T-07 cleanups, the T-15 post-mortem and the T-18 paced dump; 26 warning lines, none of them ours); `display` (stock, with the T-20 fix) 3,984,549 B / 97,016 B; `controller` (stock) 735,153 B / 61,812 B; `display-headless-n16r8` 3,081,789 B / 83,124 B with the virtual scale (D-12), the real web UI (T-01; `web_ui.bin` 786,236 B, git-ignored, built with Node v26.13.1) and the fork update flags (T-02); `display-headless-8m` (stock) 3,074,077 B / 82,652 B with the real web UI. All SUCCESS. **2026-12-07, T-25**, each against a clean build of `e2871df` with the same version stamp (`v1.10.0-gaggifree1-1-ge2871df-dirty`, 32 B longer than the stamp the figures above had): `controller-stm32-blackpill` 158,180 B / 28,852 B (clean 157,068 B / 24,460 B); `display-headless-n16r8` 3,085,661 B / 83,180 B (clean 3,081,825 B / 83,124 B); stock `controller` 735,185 B / 61,812 B, `display-headless-8m` 3,074,109 B / 82,652 B and `display` 3,984,605 B / 97,016 B, each equal to the clean build. All SUCCESS. **2026-12-07, T-27**, with build stamp `v1.10.0-gaggifree1-5-g20fc70d-dirty`: `controller-stm32-blackpill` 158,204 B / 28,852 B; stock `controller` 735,185 B / 61,812 B, matching T-25's same-length-stamp size; `display-headless-n16r8` 3,086,333 B / 83,180 B. All SUCCESS. The display image also includes T-26's concurrent machine-profile changes, so its size delta is not attributable to T-27. **2026-12-07, T-22** (stamp `v0.0.0-g539e877-dirty`, L-166): `controller-stm32-blackpill` 158,196 B / 28,852 B; `display-headless-n16r8` 3,086,509 B / 83,180 B; stock `controller` 735,153 B / 61,812 B with an empty stamp. All SUCCESS. **2026-12-07, flashed images** (clean worktree at `86e934a`, stamp `v1.10.0-gaggifree1-7-g86e934a`, web UI rebuilt, bundle 786,424 B): `controller-stm32-blackpill` 158,204 B / 28,852 B; `display-headless-n16r8` 3,086,525 B / 83,180 B. All SUCCESS. **2026-12-07, T-30** (stamp `v0.0.0-g4409523-dirty`, L-168): `stm32-bootloader` 1,844 B of 16,368 B (read the linker's `Memory region` lines; PlatformIO's size line says 0 B); `controller-stm32-blackpill-a` 159,660 B / 28,852 B, image 160,180 B, 65 % of slot A; `-b` 159,668 B / 28,852 B; `controller-stm32-blackpill` 158,196 B / 28,852 B and `display-headless-n16r8` 3,086,509 B / 83,180 B, both as at T-22; stock `controller` 735,153 B / 61,812 B. All SUCCESS. **2026-12-08, T-31** (stamp `v0.0.0-g6d90292-dirty`, L-169): `stm32-bootloader` (v2) 8,100 B of 16,368 B; `controller-stm32-blackpill-a` and `-b` 160,764 B / 29,052 B each, images 161,284 B; `controller-stm32-blackpill` 158,196 B / 28,852 B, unchanged; `display-headless-n16r8` 3,415,205 B / 84,444 B with both controller images and the flashed web UI bundle; stock `controller` 735,153 B / 61,812 B, byte-identical to a clean build of `6d90292`. All SUCCESS. **2026-12-08, T-32** (stamp `v0.0.0-g6c5823a`, clean, L-171): `controller-stm32-blackpill-a` and `-b` 160,748 B / 29,052 B, images 161,268 B; `controller-stm32-blackpill` 158,188 B / 28,852 B; `display-headless-n16r8` 3,415,173 B / 84,444 B (the flashed `8edc163` build has the same size); stock `controller` 735,153 B / 61,812 B. All SUCCESS. **2026-12-08, T-35** (stamp `v0.0.0-g68682c2-dirty`, L-173): `display-headless-n16r8` 3,417,517 B / 84,468 B with both slot builds (160,764 B / 29,052 B, images 161,284 B); `controller-stm32-blackpill` 158,196 B / 28,852 B; stock `controller` 735,153 B / 61,812 B, `display` 3,985,297 B / 97,016 B and `display-headless-8m` 3,074,821 B / 82,652 B, each the same size as a build of `68682c2` with the same stamp; at the same path the stock display images differ from it only in the build time, the hashes and log line numbers (`__LINE__` in `ESP_LOGx`). All SUCCESS. **2026-12-08, T-34** (no firmware change; a throwaway clone of `master` with a local tag, stamp `v1.10.0-gaggifree1`, L-177): `display-headless-n16r8` 3,417,517 B / 84,468 B with both slot builds (160,764 B / 29,052 B, images 161,284 B) and the web UI (786,424 B); `stm32-bootloader` 8,100 B of 16,368 B; the same sizes as T-35. All SUCCESS. **2026-12-08, T-61** (stamp `v1.10.0-gaggifree1-8-g2fcb991-dirty`, L-186): `controller-stm32-blackpill` 159,060 B / 28,868 B (+856 B / +16 B); `-a` and `-b` 161,628 B / 29,068 B, images 162,148 B; stock `controller` 735,185 B / 61,812 B. SUCCESS. **2026-12-09, T-77** (stamp `v1.10.0-gaggifree1-40-gb2d1fc4`, L-198): `controller-stm32-blackpill` 159,900 B / 28,884 B with the latch fix (+856 B / +16 B against `f0324cc` with one stamp); before the latch fix `-a` and `-b` 162,196 B / 29,084 B, images 162,708 B, and `display-headless-n16r8` 2,635,745 B / 84,940 B without the web UI bundle; stock `controller` 735,185 B / 61,812 B, identical to `f0324cc` apart from the ELF file's hash. SUCCESS. |
| Tests | `python -m platformio test -e native` runs here since T-09 (2026-12-06; WinLibs GCC 16.2.0 from winget, its `bin` on the user PATH; `[env:native]` unchanged): **14 of 15 suites pass, 185 test cases, 0 failed**, about 18 s. Re-run on 2026-12-06 after T-19 and T-20: **15 of 16 suites, 190 test cases, 0 failed** (T-19 added `test_thermocouple_filter`, 5 tests; T-20 has no host test). That includes every suite first run by hand with zig: `test_board_check` (18 tests), `test_task_watchdog` (20, T-05), `test_diag_logic` (10, T-06), `test_usb_log_logic` (14, T-17), `test_uart_ota_refusal` (9, T-07), `test_postmortem_logic` (30, T-15) and `test_log_backlog` (8, T-18). `test_ota_loadtest` does not build on Windows (needs POSIX sockets, `arpa/inet.h`); it runs on Linux through `scripts/ota_testbench.sh`. Per-suite counts: LEDGER L-129. After T-25 (2026-12-07): **16 of 17 suites, 212 test cases, 0 failed**; T-25 added `test_remote_log` (22 tests, 15 mutations caught). For T-26, `node --test` in `web/` passes **33 tests**, including 5 new heater-wattage tests; ESLint has no errors (13 existing warnings elsewhere), and `npm run build` succeeds. For T-27, `test_heater_autotune` (1), `test_autotune_simc` (5) and `test_task_watchdog` (20) pass: **26 focused cases**. The first full native run after T-27 (2026-12-07) found `test_heater_coordinator` and `test_simple_pid_rate` broken by T-27's shared stub `Arduino.h`; with that header gated on `GM_TEST_HEATER_AUTOTUNE_STUBS`: **17 of 17 suites (without `test_ota_loadtest`), 213 test cases, 0 failed** (L-167). After T-30 (2026-12-07): **18 of 18 suites (without `test_ota_loadtest`), 243 test cases, 0 failed**; T-30 added `test_slots_logic` (30 tests: header, CRC against the Python writer, `decide()`, vector table, output pins) (L-168). After T-31 (2026-12-08): **21 of 21 suites (without `test_ota_loadtest`), 290 test cases, 0 failed**; T-31 added `test_uart_ota_slots` (16), `test_boot_link` (9) and `test_boot_receiver` (22), and 24 deliberate mutations were all caught (L-169). After T-33 (2026-12-08): **22 of 22 suites (without `test_ota_loadtest`), 296 test cases, 0 failed**; T-33 added `test_frozen_link` (6), the guard for the J1 format the bootloader on the board relies on: run it after every upstream merge (STM32-PORT.md 13.11, L-170). After T-35 (2026-12-08): **23 of 23 suites (without `test_ota_loadtest`), 309 test cases, 0 failed**; T-35 added `test_startup_mode_hold` (10) and 3 cases in `test_uart_ota_slots`, and 7 deliberate mutations were all caught (L-173). After T-34 (2026-12-08): **24 of 24 suites (without `test_ota_loadtest`), 320 test cases, 0 failed**; T-34 added `test_ota_version_order` (11), how the module orders the fork's version stamps, and 3 deliberate mutations were all caught (L-174). **Simulator (SQ-07, L-176):** `bash scripts/sim.sh run --headless` runs upstream's `display-sim` in WSL2 from any checkout, web UI on `http://127.0.0.1:8080/` (`localhost` waits on IPv6 from Windows, L-188); see AGENTS.md (Testing). In CI on Linux since T-38 (2026-12-08, L-175): 24 of 24 suites, 316 cases, 0 failed, `test_ota_loadtest` included. **BlackPill sim (SQ-07 stage 4a, L-178):** `bash scripts/sim.sh stm32 run --for 30` builds both STM32 images on Windows and boots them in Renode in WSL2; `bash scripts/sim.sh stm32 test` runs the Robot tests in `sim-stm32/tests/` (1 test: boot and the link-loss stop; passed 2026-12-08). After SQ-07 stage 4b (2026-12-08, L-181): 6 suites, 19 tests, all passing (T-61, 2026-12-08: 7 suites, 26 tests with `fault_traps.robot`; host tests 26 of 26 suites, 342 cases): boot, flash (a whole install over J1, a write over unerased flash, injected faults, a reset during an erase), reset flags (power-on, watchdog reset counted as a failed trial), DMA ring, clocks, and register-level checks of the models' edge cases. After SQ-07 stage 4c (2026-12-09, L-193): 8 suites, 29 tests with T-61's; `plant.robot` adds the zero-cross count, the heat-up and hold, and the outputs off when the pings stop. After T-77 (2026-12-09, L-198): host tests 28 of 28 suites (without `test_ota_loadtest`), 389 cases, 0 failed, with `test_heater_rise_guard` (32, 10 deliberate mutations caught); the BlackPill sim adds `heater_rise.robot` (1 test: the heater-not-rising stop without mains), and it and `plant.robot` pass. |
=======
| Firmware changes | All behind build flags; the stock `controller` binary is byte-identical to the baseline (735,153 B). Controller: `GAGGIUINO_V3_STM32` in `ControllerConfig.h`, fixed board selection with a hardware check (`detectBoard()`, `GaggiuinoV3Check.cpp`, `BoardCheck.h`), ADS1015 option in `ADSAdc` (`-DGM_ADC_ADS1015`), the shim library `ports/stm32/stm32_compat`, `scripts/stm32_sources.py`, a FreeRTOS start-up in `src/controller/main.cpp`, a fail-safe that drives the outputs off in every fault path (`src/controller/stm32_failsafe.cpp`, `GaggiuinoV3Outputs.h`, T-04), a task watchdog: loop, heater, thermocouple, ADC and pump tasks mark themselves alive and a top-priority supervisor reloads `IWatchdog` only while all marks are fresh (`src/controller/stm32_task_watchdog.cpp`, `ports/stm32/stm32_compat/src/gm_task_watchdog{,_logic}.h`, guarded marks in four peripheral task loops, T-05, L-147), bring-up diagnostics behind `GM_STM32_DIAG` (on in the env): a priority-0 task logs every task's stack margin, the heap, the main stack, ADC timing and the watchdog's mark gaps over USB CDC every 10 s and never waits for the host (`src/controller/stm32_diag.cpp`, `gm_diag{,_logic}.h`, T-06, L-148), and a log that never waits for the host either: `gm_log` and the diagnostics write through `gm_usb_try_write()`, which queues a line only if the whole line fits the USB queue (4 packets) and otherwise drops and counts it (`esp_compat.cpp`, `gm_usb_log{,_logic}.h`, T-17, L-149), and the T-07 cleanups: the UART OTA receiver is replaced by one that only refuses, with the same answers and no task, queue or buffers (`UartOtaReceiverStm32.cpp`, `UartOtaRefusal.h`, `scripts/stm32_sources.py`, L-150), an exact-typed `Wire1.begin` in the shim, and the `USB_*_STRING` flags the core reads, and a fault post-mortem (T-15, L-151, L-152): after the outputs are off every stop writes why it stopped (reason, IPSR, stacked PC/LR or caller, fault status registers, stalled task) into the RTC backup registers, `setup()` reads and clears it and the RCC reset flags, and a priority-0 task `postmortem` reports both each time a terminal opens the port (`src/controller/stm32_postmortem.cpp`, `gm_postmortem{,_logic}.h`); the 32 unused interrupt vectors are aliases of the stop; `-DGM_STM32_TEST_FAULT=1`/`=2` (off by default) faults on purpose for T-12, and a paced `S` status dump (T-18, L-153): the dump's lines go into a 2 KB backlog (`gm_log_burst_*`, `esp_compat.cpp`, `gm_log_backlog_logic.h`, two guarded calls in `GaggiMateController::handleSerialCommand`) and the loop task sends as many whole lines as the USB queue takes after each pass. Display: `GM_HEADLESS_*_PIN` flags in `HeadlessDriver.h`; `GM_OTA_RELEASE_URL`, `GM_OTA_DISPLAY_FIRMWARE`, `GM_OTA_DISPLAY_FILESYSTEM` (`WebUIPlugin.h`) and `GM_OTA_NO_CONTROLLER_UPDATE` (`GitHubOTA.h`) for the update path (T-02, L-145; the stock `display-headless-8m` binary is unchanged). SQ-03 / T-25 (2026-12-07, on the machine since the same day, L-167): behind `-DGM_REMOTE_LOG` in `controller-stm32-blackpill` and `display-headless-n16r8` only, the controller's log and serial console also travel over J1 as channel 2 (`UartLog.h`); the controller keeps a 4 KB ring of lines (`src/controller/stm32_remote_log.cpp`, `gm_remote_log{,_logic}.h`) fed by `gm_log`, the diagnostics and the post-mortem report, and the module keeps 32 KB in PSRAM and serves `GET /api/controller/log` and `POST /api/controller/console` (`src/display/core/ControllerLog.cpp`, `LogTextRing.h`, `WebUIPlugin`); the facades gained `uartTransport()`, `uartPort()` and `onPumpPass()` behind the same flag. T-27 (2026-12-07, verified on mains the same day, L-167): `Heater::loopAutotune()` additionally marks `TASK_HEATER` at each approximately 1 s control-cycle boundary so the T-05 watchdog survives the heater-off baseline and the full-power tune; watchdog timeouts and fail-safe behavior are unchanged (L-163). SQ-02 stage 1 / T-30 (2026-12-07, built and host-tested, not flashed, L-168, STM32-PORT.md 13.15): a bootloader of our own in sector 0 (`env:stm32-bootloader`, `src/stm32_bootloader/`, no framework) and two slot builds of the controller (`controller-stm32-blackpill-a` and `-b`, behind `-DGM_STM32_SLOTS`), with the shared slot logic in `gm_slots_logic.h` and `gm_boot_outputs.h`, `slot.bin` and the ST-Link upload in `scripts/stm32_slot_image.py` and `scripts/gm_slot_header.py`, the confirm after 60 s in `src/controller/stm32_slots.cpp` and `GaggiMateController::slotConfirmReady()`, and the reset cause through BKP18R in `stm32_postmortem.cpp`. `controller-stm32-blackpill` builds as before; since the T-30 bench the board runs the bootloader and slot A, so flash `controller-stm32-blackpill-a`, and `controller-stm32-blackpill` only to remove the bootloader. SQ-02 stage 2 / T-31 (2026-12-08, built and host-tested, not flashed, L-169, STM32-PORT.md 13.16): bootloader v2 takes updates over J1 (`src/stm32_bootloader/boot_update.cpp`; pure logic in `gm_boot_link_logic.h`, `gm_boot_receiver_logic.h`, `gm_md5.h`, `gm_slots_ota.h`) and drives PA2 to the UART's idle level from boot; the shared `INFO`/`ACTIVATE` protocol is `lib/NanoPbComm/src/uart/UartOtaSlots.h`; the slot builds answer `INFO` and hand `BEGIN` and `ACTIVATE` to the bootloader when the machine is idle (`UartOtaReceiverStm32.cpp`, `gm_slots_info()`, `GaggiMateController::slotEnterUpdate()`); the module carries both slot builds (`scripts/build_controller_images.sh`, `scripts/embed_controller_images{,_pre}.py`, git-ignored `src/display/controllerimages/`) and updates the controller at start (`src/display/core/ControllerSlots.cpp`, `-DGM_CONTROLLER_SLOTS` in `display-headless-n16r8` only). Benched on the machine by T-32 (2026-12-08, L-171, STM32-PORT.md 13.17), which added `-DGM_STM32_TEST_FAULT_EVERY_BOOT` (test builds only: the T-12 test fault at every boot, for a crash loop). T-35 (2026-12-08, L-173, STM32-PORT.md 13.18), module only, behind `GM_CONTROLLER_SLOTS`: the startup mode and the auto-wakeup's Brew wait in Standby until the start-up check has decided, for at most 60 s (`ControllerSlots::holdMode()` and `loop()`, `StartupModeHold.h`, one guarded block each in `Controller::onSystemInfo()`, `AutoWakeupPlugin` and `src/display/main.cpp`), and the rejection notes count the rejecting crash (`gm_uart_ota::failedTrials()`). T-61 (2026-12-08, L-186, STM32-PORT.md section 14), every STM32 build, no flag: `gm_fault_traps_enable()` in `setup()` (`src/controller/stm32_fault_traps.cpp`, `gm_fault_traps{,_logic}.h`) sets `VTOR`, `CCR.DIV_0_TRP`, the MemManage, BusFault and UsageFault vectors, and four MPU regions: SRAM execute-never, no access below 0x08000000 (null pointers), 32 B guards at the bottom of the main stack and of the running task's stack (moved by `traceTASK_SWITCHED_IN()`); the 64-bit division's `__aeabi_ldiv0` traps too; the stop turns the MPU off after the outputs and records `guard=<stack>`; the diagnostics measure stacks above the guards; test faults `=3` to `=8`. Not flashed. |
| Builds (2026-12-06) | `controller-stm32-blackpill` 157,028 B flash / 24,460 B RAM with T-19 (157,012 B before; with the T-04 fail-safe, the T-05 task watchdog, the T-06 diagnostics, the T-17 non-blocking log, the T-07 cleanups, the T-15 post-mortem and the T-18 paced dump; 26 warning lines, none of them ours); `display` (stock, with the T-20 fix) 3,984,549 B / 97,016 B; `controller` (stock) 735,153 B / 61,812 B; `display-headless-n16r8` 3,081,789 B / 83,124 B with the virtual scale (D-12), the real web UI (T-01; `web_ui.bin` 786,236 B, git-ignored, built with Node v26.13.1) and the fork update flags (T-02); `display-headless-8m` (stock) 3,074,077 B / 82,652 B with the real web UI. All SUCCESS. **2026-12-07, T-25**, each against a clean build of `e2871df` with the same version stamp (`v1.10.0-gaggifree1-1-ge2871df-dirty`, 32 B longer than the stamp the figures above had): `controller-stm32-blackpill` 158,180 B / 28,852 B (clean 157,068 B / 24,460 B); `display-headless-n16r8` 3,085,661 B / 83,180 B (clean 3,081,825 B / 83,124 B); stock `controller` 735,185 B / 61,812 B, `display-headless-8m` 3,074,109 B / 82,652 B and `display` 3,984,605 B / 97,016 B, each equal to the clean build. All SUCCESS. **2026-12-07, T-27**, with build stamp `v1.10.0-gaggifree1-5-g20fc70d-dirty`: `controller-stm32-blackpill` 158,204 B / 28,852 B; stock `controller` 735,185 B / 61,812 B, matching T-25's same-length-stamp size; `display-headless-n16r8` 3,086,333 B / 83,180 B. All SUCCESS. The display image also includes T-26's concurrent machine-profile changes, so its size delta is not attributable to T-27. **2026-12-07, T-22** (stamp `v0.0.0-g539e877-dirty`, L-166): `controller-stm32-blackpill` 158,196 B / 28,852 B; `display-headless-n16r8` 3,086,509 B / 83,180 B; stock `controller` 735,153 B / 61,812 B with an empty stamp. All SUCCESS. **2026-12-07, flashed images** (clean worktree at `86e934a`, stamp `v1.10.0-gaggifree1-7-g86e934a`, web UI rebuilt, bundle 786,424 B): `controller-stm32-blackpill` 158,204 B / 28,852 B; `display-headless-n16r8` 3,086,525 B / 83,180 B. All SUCCESS. **2026-12-07, T-30** (stamp `v0.0.0-g4409523-dirty`, L-168): `stm32-bootloader` 1,844 B of 16,368 B (read the linker's `Memory region` lines; PlatformIO's size line says 0 B); `controller-stm32-blackpill-a` 159,660 B / 28,852 B, image 160,180 B, 65 % of slot A; `-b` 159,668 B / 28,852 B; `controller-stm32-blackpill` 158,196 B / 28,852 B and `display-headless-n16r8` 3,086,509 B / 83,180 B, both as at T-22; stock `controller` 735,153 B / 61,812 B. All SUCCESS. **2026-12-08, T-31** (stamp `v0.0.0-g6d90292-dirty`, L-169): `stm32-bootloader` (v2) 8,100 B of 16,368 B; `controller-stm32-blackpill-a` and `-b` 160,764 B / 29,052 B each, images 161,284 B; `controller-stm32-blackpill` 158,196 B / 28,852 B, unchanged; `display-headless-n16r8` 3,415,205 B / 84,444 B with both controller images and the flashed web UI bundle; stock `controller` 735,153 B / 61,812 B, byte-identical to a clean build of `6d90292`. All SUCCESS. **2026-12-08, T-32** (stamp `v0.0.0-g6c5823a`, clean, L-171): `controller-stm32-blackpill-a` and `-b` 160,748 B / 29,052 B, images 161,268 B; `controller-stm32-blackpill` 158,188 B / 28,852 B; `display-headless-n16r8` 3,415,173 B / 84,444 B (the flashed `8edc163` build has the same size); stock `controller` 735,153 B / 61,812 B. All SUCCESS. **2026-12-08, T-35** (stamp `v0.0.0-g68682c2-dirty`, L-173): `display-headless-n16r8` 3,417,517 B / 84,468 B with both slot builds (160,764 B / 29,052 B, images 161,284 B); `controller-stm32-blackpill` 158,196 B / 28,852 B; stock `controller` 735,153 B / 61,812 B, `display` 3,985,297 B / 97,016 B and `display-headless-8m` 3,074,821 B / 82,652 B, each the same size as a build of `68682c2` with the same stamp; at the same path the stock display images differ from it only in the build time, the hashes and log line numbers (`__LINE__` in `ESP_LOGx`). All SUCCESS. **2026-12-08, T-34** (no firmware change; a throwaway clone of `master` with a local tag, stamp `v1.10.0-gaggifree1`, L-177): `display-headless-n16r8` 3,417,517 B / 84,468 B with both slot builds (160,764 B / 29,052 B, images 161,284 B) and the web UI (786,424 B); `stm32-bootloader` 8,100 B of 16,368 B; the same sizes as T-35. All SUCCESS. **2026-12-08, T-61** (stamp `v1.10.0-gaggifree1-8-g2fcb991-dirty`, L-186): `controller-stm32-blackpill` 159,060 B / 28,868 B (+856 B / +16 B); `-a` and `-b` 161,628 B / 29,068 B, images 162,148 B; stock `controller` 735,185 B / 61,812 B. SUCCESS. **2026-12-09, T-37** (stamp `v1.10.0-gaggifree1-37-g64445b5-dirty`, L-197): `display-headless-n16r8` 3,426,541 B / 84,940 B with both slot builds (161,660 B / 29,068 B, images 162,180 B); `controller-stm32-blackpill` 159,060 B / 28,868 B and stock `controller` 735,185 B / 61,812 B, as at T-61; `compare_images.sh` against `2d8da60`: all 9 images identical, the bootloader included. All SUCCESS. |
| Tests | `python -m platformio test -e native` runs here since T-09 (2026-12-06; WinLibs GCC 16.2.0 from winget, its `bin` on the user PATH; `[env:native]` unchanged): **14 of 15 suites pass, 185 test cases, 0 failed**, about 18 s. Re-run on 2026-12-06 after T-19 and T-20: **15 of 16 suites, 190 test cases, 0 failed** (T-19 added `test_thermocouple_filter`, 5 tests; T-20 has no host test). That includes every suite first run by hand with zig: `test_board_check` (18 tests), `test_task_watchdog` (20, T-05), `test_diag_logic` (10, T-06), `test_usb_log_logic` (14, T-17), `test_uart_ota_refusal` (9, T-07), `test_postmortem_logic` (30, T-15) and `test_log_backlog` (8, T-18). `test_ota_loadtest` does not build on Windows (needs POSIX sockets, `arpa/inet.h`); it runs on Linux through `scripts/ota_testbench.sh`. Per-suite counts: LEDGER L-129. After T-25 (2026-12-07): **16 of 17 suites, 212 test cases, 0 failed**; T-25 added `test_remote_log` (22 tests, 15 mutations caught). For T-26, `node --test` in `web/` passes **33 tests**, including 5 new heater-wattage tests; ESLint has no errors (13 existing warnings elsewhere), and `npm run build` succeeds. For T-27, `test_heater_autotune` (1), `test_autotune_simc` (5) and `test_task_watchdog` (20) pass: **26 focused cases**. The first full native run after T-27 (2026-12-07) found `test_heater_coordinator` and `test_simple_pid_rate` broken by T-27's shared stub `Arduino.h`; with that header gated on `GM_TEST_HEATER_AUTOTUNE_STUBS`: **17 of 17 suites (without `test_ota_loadtest`), 213 test cases, 0 failed** (L-167). After T-30 (2026-12-07): **18 of 18 suites (without `test_ota_loadtest`), 243 test cases, 0 failed**; T-30 added `test_slots_logic` (30 tests: header, CRC against the Python writer, `decide()`, vector table, output pins) (L-168). After T-31 (2026-12-08): **21 of 21 suites (without `test_ota_loadtest`), 290 test cases, 0 failed**; T-31 added `test_uart_ota_slots` (16), `test_boot_link` (9) and `test_boot_receiver` (22), and 24 deliberate mutations were all caught (L-169). After T-33 (2026-12-08): **22 of 22 suites (without `test_ota_loadtest`), 296 test cases, 0 failed**; T-33 added `test_frozen_link` (6), the guard for the J1 format the bootloader on the board relies on: run it after every upstream merge (STM32-PORT.md 13.11, L-170). After T-35 (2026-12-08): **23 of 23 suites (without `test_ota_loadtest`), 309 test cases, 0 failed**; T-35 added `test_startup_mode_hold` (10) and 3 cases in `test_uart_ota_slots`, and 7 deliberate mutations were all caught (L-173). After T-34 (2026-12-08): **24 of 24 suites (without `test_ota_loadtest`), 320 test cases, 0 failed**; T-34 added `test_ota_version_order` (11), how the module orders the fork's version stamps, and 3 deliberate mutations were all caught (L-174). **Simulator (SQ-07, L-176):** `bash scripts/sim.sh run --headless` runs upstream's `display-sim` in WSL2 from any checkout, web UI on `http://127.0.0.1:8080/` (`localhost` waits on IPv6 from Windows, L-188); see AGENTS.md (Testing). In CI on Linux since T-38 (2026-12-08, L-175): 24 of 24 suites, 316 cases, 0 failed, `test_ota_loadtest` included. **BlackPill sim (SQ-07 stage 4a, L-178):** `bash scripts/sim.sh stm32 run --for 30` builds both STM32 images on Windows and boots them in Renode in WSL2; `bash scripts/sim.sh stm32 test` runs the Robot tests in `sim-stm32/tests/` (1 test: boot and the link-loss stop; passed 2026-12-08). After SQ-07 stage 4b (2026-12-08, L-181): 6 suites, 19 tests, all passing (T-61, 2026-12-08: 7 suites, 26 tests with `fault_traps.robot`; host tests 26 of 26 suites, 342 cases): boot, flash (a whole install over J1, a write over unerased flash, injected faults, a reset during an erase), reset flags (power-on, watchdog reset counted as a failed trial), DMA ring, clocks, and register-level checks of the models' edge cases. After SQ-07 stage 4c (2026-12-09, L-193): 8 suites, 29 tests with T-61's; `plant.robot` adds the zero-cross count, the heat-up and hold, and the outputs off when the pings stop. After T-37 (2026-12-09, L-197): host tests 27 of 27 suites (without `test_ota_loadtest`), 366 cases, 0 failed; `followup.robot` (3 tests, passing) shows the real bootloader leaving on the follow-up's `ABORT`. |
>>>>>>> 27c5b990ce01745319b433facc77c50083cce005
| Machine-profile wattage | T-26 (2026-12-07): optional top-level `heaterWattage` (300 to 1500 W) is validated by the web app and display firmware, retained in saved profile references and exports, and autofills the Calibration tab's autotune input without overwriting later manual edits. T-26 gave both Gaggia Classic profiles revision 2 with 1360 W; **T-28 (2026-12-09, L-191) took that back out**: they are upstream's revision 1 again, and 1360 W is the default anyway. Profiles without the field keep the existing default. Browser-verified with a 950 W saved reference; all required firmware builds pass. No autotune was started and nothing was flashed. See LEDGER L-162. |

## 3. Decisions in force

- D-01: the target is the owner's socketed-BlackPill PCB v3.
- D-06: fork and repo layout.
- D-07: the ADS1015 is handled in firmware, not by swapping U4.
- D-08: board detection is skipped in the V3 build, with a hardware check instead.
- D-10: the display is the owner's headless module, with its wiring reused through pin flags.
- D-11: the goal is a drop-in software swap on unchanged hardware; the controller runs on the
  BlackPill through the STM32 port; the RedPill/ESP32 adapter and the touch display are
  shelved; no upstreaming.
- D-12: weight targets without a scale use upstream's virtual scale (pump flow estimate),
  enabled with `-DNIGHTLY_BUILD` in the module's build.
- D-17 (2026-12-08, replaces D-14): releases come back. The module updates over Wi-Fi from the fork's releases with
  Update in the web UI.
- D-19 (2026-12-08): no nightly. A change that needs the machine goes out as a test build, the pre-release
  `v<upstream>-g<sha>`, which the agent publishes (`scripts/release_fork.sh --test --build`) and installs
  (`python scripts/bench/gm.py update <tag>`) without asking (AGENTS.md hard rule 5). **Not run on the machine yet**
  (T-60, L-184): the module there needs one more release, `v1.10.0-gaggifree2`, before it can install by tag.

## 4. Known problems still open

Details and mitigations: LEDGER section 9.

1. **STM32 port run-time behaviour (R-16).** Runs on the owner's board, mains unplugged (T-12,
   L-155): board check, idle stacks, heap (41 KB free) and ADC timing (500 SPS, 0 errors) are
   recorded; both deliberate fault builds stopped, reset and reported as designed; a valve output
   was seen driven off at a stop (T-13, L-157). Still open: behaviour under load (brew, steam,
   pump and heater with mains, T-14), stack sizing after those paths have run, and the 1 or 2
   ADC stalls of 10 ms or more that every boot shows before the controller is ready (R-03).
2. **Mains (R-08, T-14).** The owner runs the machine on mains and it works (L-159), but no log
   was taken under load, and PLAN phase 6 (fault injection included) was not run step by step;
   T-14 is deferred, not done. Q-06: Mean Well rates the IRM-10-5 at 3 kVAC input to output, so a
   PC on the BlackPill's USB-C for logs is acceptable (a laptop on battery adds margin). Leave the
   ST-Link unplugged while mains is on: its 3.3 V would meet the board's own 3.3 V rail.
3. **SD card (R-19, T-21).** The card in the module's breakout does not start in 1-bit SD_MMC
   mode (`0x107`). The owner reports past cabling trouble; SPI mode is the software option.
   Shot history is on the module's flash meanwhile.
4. **Web UI updates (R-17).** Fixed in firmware by T-02 (L-145, built, not run): the
   module's update check follows the fork's releases, downloads
   `display-headless-n16r8-firmware.bin` and never offers a controller update. The fork has
   no release yet. On 2026-12-08 the owner chose releases as the module's Wi-Fi update (D-17,
   replacing D-14), with `scripts/release_fork.sh` and the tag scheme in [RELEASES.md](RELEASES.md).
   T-34 readied the script on 2026-12-08 (L-177, dry runs only), and SQ-05 stage 2 installs the first release off mains. Until then,
   both boards are flashed over the ST-Link and USB (PLAN section 3 rule 4).
5. **Rollback (R-21).** No backups were taken (the owner's choice, T-11). Rolling back means a
   current Gaggiuino release on the BlackPill and reinstalling the module with the
   third-party loader (L-135), as first done.
6. **Upstream's link-loss behaviour.** On a link drop the module goes to Standby (heater off);
   since T-20 it also ends a running brew. Heating resumes only when the owner selects Brew.
7. **PID Autotune (T-27), closed 2026-12-07.** The owner's run showed the in-progress UI but no full-power stage. Source inspection found
   that the whole tune starved the STM32 heater-task watchdog, allowing a fail-safe reset during the roughly 6 s baseline.
   The fix and 26 focused host tests pass, and the firmware builds, but none of that proves the physical tune. Flash and
   bench gates are in TASKS T-27; keep this item open until those pass (L-163). **Passed on mains (L-167):** full power after
   the flat cycles, heater mark gap 1 s, no reset, gains saved. Open: the new gains overshot a heat-up by 3.0 C and settle
   slowly; they have not been compared with the profile's. **Do not reload or restore the Gaggia Classic profile without
   keeping the tuned `pid`** (section 2, `30.056,0.334,138.830,0.735`): Save would put the profile's gains over them.
   Until the module runs a build with T-28 (L-191) the web UI asks for a reload that changes nothing else. After that, such
   a prompt means the profile really changed, and the warning still holds.

Closed today: the ADC chip is an ADS1015 (R-02, Q-01), the crystal is 25 MHz (R-18), GPIO17 is
the module's TX (R-20), the sensor is 12 bar (Q-11).

## 5. What to do next

T-01 to T-13, T-15 to T-20, T-22, T-25 to T-28, T-30 to T-33 and T-38 are done, T-25, T-27, T-30 and T-32 verified on the machine (T-11 skipped by the owner, T-16 closed by T-38,
T-14 and T-21 deferred by the owner on 2026-12-07). Take the next card from [TASKS.md](TASKS.md) and follow its
protocol: one card per session. The owner's focus now is maintenance (2026-12-07):

1. **T-28, profile reload versus tuned gains, is merged but not on the module** (2026-12-09, `579e292`, L-191). It goes
   there with the next release or module flash, which needs the owner's word. Until then the false prompt is still there.
   The reload warning in section 4 item 7 holds before and after. Once it is on: Settings, Machine shows no "Profile has
   been updated" prompt ("Settings differ from this profile" is expected with tuned gains; do not restore the defaults),
   and `gm.py settings pid` still shows the tuned gains.
2. **Upstream changes** come in by [UPSTREAM.md](UPSTREAM.md) (T-23, done 2026-12-08). The first run merged upstream up to
   `27fe64d`, two link fixes after `v1.10.0`, built and host-tested, not on the machine (L-185).
3. **Updating the BlackPill through the module** is the side quest
   [SQ-02](side-quests/SQ-02-blackpill-update-through-module.md) (was T-24). Stage 0 (design)
   was written on 2026-12-07 in [STM32-PORT.md section 13](STM32-PORT.md): a bootloader of our
   own in sector 0, two slots that run in place with trial boot and revert, and the module
   updating the controller on its own at start. The owner took the defaults of Q4 (13.14). Stage 1 is
   **T-30, done 2026-12-07** (STM32-PORT.md 13.15, L-168): the bootloader (`env:stm32-bootloader`) and the
   controller linked for slot A or B (`-a`, `-b`), built, host-tested and run on the board off mains. The
   BlackPill now runs bootloader v1 and slot A. Stage 2 is **T-31, built and host-tested 2026-12-08, not flashed**
   (STM32-PORT.md 13.16, L-169): bootloader v2 receives over J1, the slot builds answer `INFO` and hand `BEGIN` and
   `ACTIVATE` to it, and the module carries both slot builds (`scripts/build_controller_images.sh`) and updates the
   controller at start. Stage 3 is **T-32, done 2026-12-08** (STM32-PORT.md 13.17, L-171): benched on the machine off mains,
   every case that could be staged ended as designed. **SQ-02 is done: update the controller by flashing the module** built
   after `scripts/build_controller_images.sh` (RELEASES.md section 1). The ST-Link is for recovery and for the bootloader
   only. Open from the bench: one follow-up note went missing once (not reproduced). **T-34 (SQ-05 stage 1) is done
   (2026-12-08, L-177, dry runs only):** `scripts/release_fork.sh` publishes a release with the controller inside the
   module image (its nightly mode went with D-19); SQ-05 stage 2 followed the same day (L-179). **T-35** (L-173, STM32-PORT.md 13.18, built and host-tested) makes the module update the controller before
   it applies the startup mode, and the rejection note count every crash. The release on the machine has it, and the update
   before Brew was seen by log on mains (L-180); the outputs over SWD and the crash-loop note are still unchecked. **T-37 (built,
   host-tested and sim-tested 2026-12-09, L-197; the bench check of a refused `ACTIVATE` is still due)** stops the follow-up from keeping a waiting bootloader
   in update mode: it sends `ABORT` once when the bootloader answers and holds a slot it can start, and otherwise pauses `INFO`
   for 40 s. What the owner's batch test should check is in the card.
4. **Controller log over Wi-Fi** ([SQ-03](side-quests/SQ-03-controller-log-over-wifi.md)) works on the machine since
   2026-12-07 (stage 2, L-167): read it with `scripts/bench/remote_log.py <log>` or `GET http://gaggimate.local/api/controller/log`,
   send `S` with `POST /api/controller/console`. Log checks need no cable while J1 is up. Stage 3 (the module's own log)
   waits for the owner (Q2).
5. **Code at upstream's bar** ([SQ-06](side-quests/SQ-06-upstream-grade-code.md), opened 2026-12-08): first a PR pipeline on the fork (T-38 CI and T-39 reviewers and merge gate, both done 2026-12-08), then cleanup cards T-40 to T-54, one session and one PR each, run by an orchestrating session. **Since T-39 every change goes through a PR (D-15).** Only T-54, the closing bench with the owner, flashes anything. Until then the machine keeps what it runs, which since SQ-05 is `v1.10.0-gaggifree1` (L-180), no longer the `8edc163` the quest planned to keep there. **T-58 is done (2026-12-08, L-187):** of the first whole-fork review's 22 serious findings, 16 were real and are fixed (PRs 23, 25, 26, 27, 29), among them an update that could erase the last confirmed controller slot while the newest image ran on trial. The module's source now switches back to the confirmed build first, but the module on the machine (`v1.10.0-gaggifree1`) does not have that yet: it arrives with the next module release. Bootloader v3, which also refuses such an update, waits for T-54's ST-Link flash.
6. **T-61, fault traps (built, host-tested and sim-tested 2026-12-08, L-186).** Not on the machine: the bench steps are in the
   card (machine unplugged at the wall, ST-Link and module only); the first brew and steam with it, on mains, are part of T-14.
   Until then the machine keeps the release it runs.
7. **T-77, the heater-not-rising stop (built and host-tested 2026-12-09, L-198).** A safety path, so it goes on the machine
   only once the owner agrees; the bench steps are in the card (the trip itself off mains, then normal use on mains). Q-16
   for the owner: is the boiler's thermal fuse still in the heater circuit? Not a blocker.
8. **Simulating the machine** ([SQ-07](side-quests/SQ-07-simulate-the-machine.md)). Stages 1 to 3 done 2026-12-08:
   the display simulator runs in WSL2 through `scripts/sim.sh` (L-176), AGENTS.md (Testing) makes a test on the PC the
   default, and the real bootloader and controller image run unchanged in Renode (stage 3). Stage 4a done 2026-12-08
   (L-178): the BlackPill sim runs in Renode in WSL2 (`sim-stm32/`, README inside):
   - `bash scripts/sim.sh stm32 run --for 30` (or without `--for`, until `bash scripts/sim.sh stm32 stop`) builds
     `stm32-bootloader` and `controller-stm32-blackpill-a` on Windows and prints the controller log, stamped with
     virtual time. `--j1 PORT` puts J1 on a TCP socket; `--monitor PORT` opens Renode's monitor.
   - `bash scripts/sim.sh stm32 test` runs the Robot tests in `sim-stm32/tests/` with `renode-test`.
   - Stage 4b done 2026-12-08 (L-181): the flash interface, the reset flags and watchdog, the DMA and the clocks are C#
     models that behave like the chip's where an update depends on them (`sim-stm32/models/`). The tests drive the real
     bootloader's update mode over J1 with `sim-stm32/tests/j1.py` (checked against the frozen J1 bytes): a whole install
     into a slot of junk, a write over unerased flash, injected flash faults, a watchdog reset counted as a failed trial,
     the DMA ring wrapping, the update mode's 30 s at 25 MHz. Fault injection for stage 5 is in the flash model
     (`flash_controller FailNextErase`, `FailNextProgram`, `ResetDuringNextErase`; `sim-stm32/README.md`).
   - Stage 4c done 2026-12-08 (L-193): a plant model (`sim-stm32/models/GaggiPlant.cs`, `gpioPortA.plant`) pulses the
     zero-cross into PA0, logs the heater, pump, valve and alt outputs, and runs a first-order boiler and a pump circuit
     that feed the MAX31855 (now `gpioPortA.max31855`) and ADS1015 models; plausible numbers, not calibrated. A stand-in
     for the module on J1 (`sim-stm32/tests/module.py`) keeps the link up, pings and sends gains and commands.
     `bash scripts/sim.sh stm32 run --for 180 --heat 93` shows the boiler heating to 93 C and holding it;
     `plant.robot` checks the 100 Hz zero-cross count, the heat-up and hold, and the outputs going off when the pings stop.
   Next: 4d (the safety tests: thermal runaway, the fail-safe, the task-watchdog stall, the post-mortem), then stage 5
   (the whole machine, including a controller update through the module). The Renode fixes in `sim-stm32/upstream/` wait
   for the owner's decision.

The deferred cards stay listed:

1. **T-14, mains tests, staged (deferred).** The owner runs PLAN phase 6 step by step; the agent prepares
   the checklist, keeps the controller log running (`scripts/bench/stm32_log.py`) and records
   results. Read PLAN section 3 first, unplug the ST-Link before mains goes on (section 4,
   item 2; Q-06 is closed), and recheck the startup ADC stalls and the stacks under
   load. The first pump run is also the first real test of the pressure sensor (0.00 bar so far
   is clamped).
2. **T-21, SD card (deferred).** Owner checks the breakout's wiring first; then SPI mode behind a flag in
   `env:display-headless-n16r8` only.
3. After T-14: size the STM32 stacks from the `[diag]` maxima (R-16, STM32-PORT.md section 10).
   Q-15 is closed: no tags or releases (D-14), until D-17 brought them back on 2026-12-08 (SQ-05).

The owner works hands-on and prefers that agents work facts out from docs, source and the
owner's own GitHub issue before asking them to inspect hardware, and that every step says up
front what to connect where.

## 6. Rules for whoever continues

- **No hardware or cable changes.** If a step needs one, record it as a blocker (PLAN
  section 1).
- **Never** run or suggest live-mains tests without the setup in PLAN section 3. Do not
  weaken the controller's boiler temperature cut-offs (over 170 C, sensor errors, and the heater-not-warming stop of
  T-77) or its link-loss logic.
- **Do not push to `upstream`.** Push branches to the fork and open pull requests; never push `master` (AGENTS.md).
- **Keep the owner's private details out of the repo.** The fork is public.
- **Treat search-engine snippets as leads.** Mark new facts in the ledger with their status.
- **Licences.** GaggiMate firmware is CC BY-NC-SA 4.0 (non-commercial, share-alike). The
  GaggiaBoard V3 files are CC0. Gaggiuino firmware is CC BY-NC 4.0. Anything added here
  inherits CC BY-NC-SA 4.0.
- Follow `.editorconfig` (LF, 4 spaces in C/C++), format C/C++ before every commit (AGENTS.md,
  hard rule 8; not `scripts/format.sh`), and keep firmware changes behind build flags or in
  `ports/stm32`.
- Do not let new ideas grow inside these docs. Park them in SHELVED.md.

## 7. How to re-check the evidence

Pinned commits (full SHAs):

| Repo | SHA |
|---|---|
| `jniebuhr/gaggimate` (`master`) | `459b16fcb5ec35d0652d3036f5bf4049be7865c2` |
| `banoz/CoffeeHat` (`HEAD`) | `47d08f2ea9fd151b9f994b2859b9594ec646e6f3` |
| `Zer0-bit/gaggiuino` (`release/stm32-blackpill`) | `bddc57a63552b921a9f54024e41bc04965fa8dd8` |
| `Zer0-bit/gaggiuino` (`main`) | `6d5594ede5fe674a9756a2af6e803ab3d873c1b1` |

Fetch the V3 schematic and README at the pinned commit:

```bash
SHA=47d08f2ea9fd151b9f994b2859b9594ec646e6f3
B=https://raw.githubusercontent.com/banoz/CoffeeHat/$SHA/Hardware/GaggiaBoard_V3
curl -sL -o GaggiaBoard_V3.sch $B/EAGLE/GaggiaBoard_V3.sch
curl -sL -o README_v3.md       $B/README.md
```

The `.sch` is Eagle XML. List which nets touch the BlackPill (U1):

```python
import sys, xml.etree.ElementTree as ET
sys.stdout.reconfigure(encoding="utf-8")   # needed on Windows (cp1252 console)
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

Gaggiuino legacy firmware facts (ADC class, zero-cross edge, pins):

```bash
SHA=bddc57a63552b921a9f54024e41bc04965fa8dd8
B=https://raw.githubusercontent.com/Zer0-bit/gaggiuino/$SHA
curl -sL $B/src/pindef.h
curl -sL $B/src/peripherals/pressure_sensor.cpp | head -20
curl -sL $B/src/peripherals/pump.h | grep -n ZC_MODE
```

GaggiMate facts are in this checkout: see the file and line references in LEDGER section 5.
The BlackPill clock facts (L-139) are in the STM32 core under
`%USERPROFILE%\.platformio\packages\framework-arduinoststm32\variants\STM32F4xx\F411C(C-E)(U-Y)\`.

## 8. Gotchas

- PlatformIO is not on PATH. Run it as `python -m platformio`, with `PYTHONUTF8=1` on Windows
  to avoid cp1252 console errors.
- The first STM32 build downloads the `ststm32` platform and a GCC 12 toolchain (about 15
  minutes here). The platform default GCC 7.2 is too old for C++17.
- The STM32 shim must stay outside `lib/`: there its `freertos/*.h` shadow ESP-IDF's in every
  ESP32 env (STM32-PORT.md section 4).
- A display firmware built without `scripts/build_webui.sh` serves an empty web UI (L-136). The bundle in `src/display/webassets/` is git-ignored: a fresh clone needs `scripts/build_webui.sh` (Git Bash, Node 26 works) before the final build.
  **Run it again whenever anything under `web/src` changed** (T-26 did): the bundle is never rebuilt by `pio run`, so a
  stale one is embedded silently. On 2026-12-07 the main checkout's bundle dated from 2026-12-06 and lacked T-26 (L-167).
- With a T-77 build on the BlackPill (L-198), Brew with the machine unplugged at the wall (BlackPill on ST-Link or USB
  power) ends in `Heater runaway` and "Temperature error, restart..." about 30 s after the heater goes to full: the heater
  warms nothing, which is what the check looks for. Keep benches off mains in Standby. A trial image that trips it before
  its 60 s confirm stays unconfirmed for that boot and confirms at the next one on mains (STM32-PORT.md section 15).
- Since T-31 (2026-12-08) `display-headless-n16r8` embeds the BlackPill's two slot builds from `src/display/controllerimages/`
  (git-ignored). Run `scripts/build_controller_images.sh` (Git Bash) before the module's build, in the same tree: without the
  images the build warns and the module never updates the controller; images from another build stop the module's build.
  Why the next gotcha happens (found in T-31): PlatformIO hashes the **names** of the source files under `src/` and `lib/`,
  and any new one wipes `.pio/build` for every env at the next `pio run`. In a fresh clone the first build creates
  `src/version.h`, so the script builds both slots in one `pio run` (T-38: CI's fresh clone lost slot A's image). Generated files that first appear during a build
  (`ca_bundle.c`, `webassets/machine_profile_schema.h`, the module's stub `controllerimages/` files) therefore wipe the image
  just built. The script writes the `controllerimages/` files itself, before the module's build, for that reason.
- The first `display-headless-n16r8` build in a fresh tree writes `lib/OTA/src/ca_bundle.c` after PlatformIO has taken its
  project checksum, so the next `pio run` of **any** env wipes `.pio/build` for every env. Build each env once more
  before relying on an image staying there (L-167).
- `gh repo fork --clone` pulls the full history, about 955 MB. Use shallow clones.
- Default branch names differ: `master` (GaggiMate), `main` (Gaggiuino; source is on
  `release/stm32-blackpill`), `HEAD` (CoffeeHat).
- Python on this Windows console defaulted to cp1252 and crashed on some characters in fetched
  HTML. Use `sys.stdout.reconfigure(encoding="utf-8")`; `python -I` ignores
  `PYTHONIOENCODING`.
- **Actions are on since 2026-12-08 (T-38), so every push to the fork now runs workflows** (public logs). Upstream's
  `build.yml`, `build-nightly.yml` and `pr-flash.yml` are disabled in the repo's settings, not in the files: do not
  enable them (RELEASES.md section 4). A new upstream workflow arrives enabled with an upstream merge: check it then.
  A pushed `v*` tag, a test build's included, starts only upstream's read-only `check.yml` and `ota-testbench.yml` (L-177), and
  `scripts/release_fork.sh` refuses to run while any workflow that publishes releases is active on the fork.
- `gh` on this fork can pick upstream as the target. Always pass `-R pvyleta/gaggimate` to `gh pr`, `gh run` and the like.

Bench (the owner's Windows PC, 2026-12-06):

- **BlackPill flashing** goes over the owner's ST-Link clone (V2, `0483:3748`) with
  `upload_protocol = stlink`. Windows needed the WinUSB driver on it, installed by the owner with
  Zadig. With the BlackPill's USB-C also plugged in, the ST-Link's 3.3 V wire should be off.
- **The BlackPill has a bootloader since 2026-12-07 (T-30), v2 since 2026-12-08 (T-32).** A new controller normally arrives
  through the module (RELEASES.md section 1). Over the ST-Link, `-e controller-stm32-blackpill-a -t upload` writes slot A as
  sequence 1 and erases slot B, so it also drops the fallback. `-e controller-stm32-blackpill -t upload` writes the old
  layout at `0x08000000` and removes the bootloader: that is the way back, not the daily path. The bootloader itself is
  flashed only with `-e stm32-bootloader -t upload`. `scripts/bench/slots_read.py` reads both slot headers over SWD.
- **Since T-35 the module's start-up update goes before the startup mode** (the owner's is Brew): the machine stays in
  Standby until the check has decided, for at most 60 s, then enters Brew (STM32-PORT.md 13.18). The update waits for Standby
  only if a mode is selected during the check, or if the check takes over 60 s. Then run
  `python scripts/bench/gm.py mode standby` (what the web UI's Standby button sends).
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
- **Simulator in WSL2 (SQ-07, L-176).** Use `scripts/sim.sh`, which handles these: `wsl.exe` without `-e` hands its
  command line to a login shell that expands `$` and quotes again; Linux git cannot read a worktree made by Windows git,
  so WSL builds print "not a git repository" and stamp an empty version; the web UI bundle must be built on Windows
  (`web/node_modules` holds Windows binaries), and `scripts/build_webui.sh` is CRLF in the working tree, which Linux
  bash rejects. Since T-62 (L-192) it compiles the display sim from a copy of the checkout on WSL's own disk, which
  every build overwrites: edit the checkout, never the copy.
- **BlackPill sim in WSL2 (SQ-07 stage 4a, L-178).** Its speed follows the PC's load (30 s virtual in 35 s on a quiet
  PC; 12 s in up to 139 s while another session compiled). Results do not change, since the sim is deterministic and
  the Robot log tester counts virtual time, but a run that couples to the wall clock (stage 5, `display-sim`) needs a
  quiet PC. The host's GNU `nm` prints Thumb functions at odd addresses; a Renode hook there never fires, so
  `sim-stm32/run.sh` clears bit 0.
- **BlackPill sim models (SQ-07 stage 4b, L-181).** A Renode platform file cannot replace an entry it takes with `using`,
  so `sim-stm32/blackpill_f411ce.repl` is the whole F411 description; change peripherals there. The flash model sees CPU
  writes only while the flash interface is unlocked (marking flash for the bus at all times made the boot four times
  slower). **Never read firmware state after a log tester pause in a test:** the pause lands at the end of a quantum, or
  not at all when the line was already logged, and the firmware moves on (the application clears BKP18R and BKP19R as
  soon as it has read them). `run.sh`'s hooks log `RCC_CSR` at the bootloader's first instruction and BKP18R/BKP19R at
  the application's, and end every line with its virtual time (` t=`, read with `Time Of` in
  `sim-stm32/tests/common.resource`): take values and times from those lines. The first version of the watchdog test
  read BKP18R after a pause; it failed in a full run and passed alone. J1 bytes sent before the update mode has
  started USART2 and its DMA are lost, as on the chip: wait 10 ms after the `runUpdate` mark. The Robot log tester drops
  entries before a match, so wait for log lines in the order they appear.
- **BlackPill sim plant (SQ-07 stage 4c, L-193).** A C# model that does not compile, or any error in a Renode script,
  makes Renode wait without a word: `run.sh --for` until its wall-time limit, `run.sh` without `--for` (as in
  `stm32 run --heat 93`) until Ctrl+C or `scripts/sim.sh stm32 stop`, `renode-test` until the suite's time limit;
  `sim-stm32/README.md` (known gaps) says how to see the compiler's errors. The controller's J1 link comes up about a second before it takes commands (the
  pump's one-second zero-cross count sits between), so commands sent at link up are dropped; the module, and the
  stand-in, send them again. `scripts/sim.sh stm32 status` lists only `stm32 run`: a `stm32 test` run or a Renode
  started by hand is not listed, so check `ps` in WSL too before a long run (T-64).
- `docs.gaggimate.eu/docs/sourcing` is a 404; the pages are `sourcing-pcb`, `pinout`,
  `flashing`.

## 9. Glossary

| Term | Meaning |
|---|---|
| BlackPill | STM32F411 dev board with two 1x20 headers (WeAct design; clones exist). The V3 board sockets one. |
| Headless | GaggiMate's display firmware without a screen: Wi-Fi, web UI, profiles. Gaggiuino has its own, incompatible headless firmware. |
| J1 | The board's 4-pin UART connector (5 V, RX, TX, GND), once for the Nextion, now for the headless module. |
| DFU | The STM32's ROM USB bootloader (BOOT0 held at reset). Not used on this machine: the owner has an ST-Link. |
| ST-Link, SWD | ST's debug probe and the two-wire debug port it drives; used to flash the BlackPill and to read its registers while it runs. |
| ZC | Zero-cross detector. Gives the firmware the mains phase for pump dimming. |
| PSM | Pulse skip modulation, the library used to dim a vibration pump with a triac. |
| SSR | Solid-state relay (heater, valve). |
| ADS1015 / ADS1115 | 12-bit and 16-bit I2C ADCs. Same pinout family, different firmware setup. |
| HX711 | Load-cell amplifier used for the scale. |
| N16R8 | ESP32-S3 module with 16 MB flash and 8 MB octal PSRAM. |
| `ControllerConfig` | GaggiMate's per-board struct of pins and capabilities. |

## 10. Resources

- GaggiMate: https://github.com/jniebuhr/gaggimate, docs at https://docs.gaggimate.eu
- GaggiaBoard V3 hardware (CC0): https://github.com/banoz/CoffeeHat
- Gaggiuino: https://github.com/Zer0-bit/gaggiuino (source on `release/stm32-blackpill`),
  docs repo https://github.com/GAGGIUINO/gaggiuino.github.io
- Third-party Gaggiuino ESP32 loader and the owner's build log:
  https://github.com/a4vgx7b2M/gaggiuino-esp32-loader (issue #22)

## 11. File map

| File | Purpose |
|---|---|
| `AGENTS.md` | Standing instructions for every AI agent: rules, commands, how to work with the owner, git workflow |
| `CLAUDE.md` | Imports AGENTS.md for Claude Code, plus a few Claude-only notes |
| `HANDOVER.md` | This file |
| `PLAN.md` | Phases with gates, rollback |
| `TASKS.md` | The agent work queue: one card per session, with the protocol every agent follows |
| `AT-THE-MACHINE.md` | The owner's checklist for the first sessions at the machine (T-10 to T-12); its status note says what was done |
| `scripts/bench/` | Bench tools: `gm.py` for the live machine over Wi-Fi (status, modes, brews, shots, settings, log), controller and module log readers, a module reset hold, a log waiter, an SWD output watcher (README inside) |
| `LEDGER.md` | Facts with sources and status, pin map, risks, decisions, open questions |
| `RELEASES.md` | How the module finds updates on the fork (both channels), the tag scheme and how the module orders versions, and how to publish a release or a test build with `scripts/release_fork.sh` and install it (T-02, T-03, T-34, T-60) |
| `STM32-PORT.md` | The controller build for the BlackPill: what it took, what is stubbed, run-time risks, review |
| `UPSTREAM.md` | How to bring in upstream's changes: review points for the port, tests, the merge-commit pull request |
| `SHELVED.md` | Ideas set aside and the branches that hold them |
| `sim-stm32/` | The BlackPill sim: Renode platform, sensor models, `run.sh` and Robot tests (SQ-07; README inside) |
| `side-quests/` | Optional projects outside the drop-in goal, one file each; index and rules in its `README.md` |
