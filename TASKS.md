# TASKS: one card per agent session

The work queue for the drop-in software swap (PLAN.md). Each card is sized for one agent
session: the owner starts a session with **"Do T-NN from TASKS.md"** and the agent does that
card and nothing else. Cards marked **owner at the machine** are run by the agent with the
owner doing the physical steps (plugging USB, pressing buttons, reading markings) and the
agent doing everything on the PC (commands, logs, records).

As of 2026-12-07.

## Protocol for the agent

1. Read [HANDOVER.md](HANDOVER.md), then your card, then the files the card lists. Do not
   read the shelved branches.
2. Check the card's **Depends on** in the table below. If a dependency is not `done`, stop
   and tell the owner.
3. Set the card's status to `in progress` in the table.
4. Work on a branch cut from `origin/master`, in a session worktree or in the main checkout. The card lands as one
   pull request, never as a commit on `master` ([AGENTS.md](AGENTS.md), Git workflow).
5. Stay inside the card. If you find other work, add it as a new card at the end of this file
   with status `proposed` instead of doing it.
6. Standing rules (PLAN section 3): no hardware or cable changes; no web UI updates except as
   PLAN section 3 rule 4 allows; do not
   weaken the thermal-runaway shutoff or the 20 s link-loss stop; no mains work without the
   owner and the PLAN section 3 setup; keep firmware changes behind build flags or in
   `ports/stm32`; never push to `upstream`; push your branch and open the pull request without asking, but
   never push `master`; tags, releases and flashing only when the owner asks.
7. Builds: `python -m platformio run -e <env>` with `PYTHONUTF8=1`. After any firmware change,
   rebuild `controller-stm32-blackpill`, `display-headless-n16r8` and the stock `controller`.
   The stock `controller` stays identical to the pull request's base, or the pull request says why
   (AGENTS.md, hard rule 3). Test on the PC first, as
   [AGENTS.md](AGENTS.md) (Testing) says: the simulator for the module, host tests for the controller.
8. When **Done when** holds: set the card to `done` with a dated one-line result under it;
   record new facts in LEDGER.md with a status (VERIFIED, DERIVED, UNVERIFIED, BENCH) and
   update the risks and questions the card touches; tick the PLAN.md items; update
   HANDOVER.md section 2 if builds, sizes or branches changed. Then commit (conventional
   message), push the branch, open the pull request with auto-merge on and see it through review
   until it is merged (AGENTS.md, Git workflow).
9. If you are blocked on something only the owner can do or decide, write it under the card
   as `Blocked:` and ask.

## Queue

| ID | Task | Who | Depends on | Status |
|---|---|---|---|---|
| T-01 | Build the real web UI into the headless firmware | agent | none | done |
| T-02 | Point web UI updates at the fork; no controller updates | agent | none | done |
| T-03 | Release pipeline on the fork | agent, owner approves publishing | T-02 | done (publishing waits for the owner) |
| T-04 | Force outputs off in the STM32 fault paths | agent | none | done |
| T-05 | Watchdog that checks the control tasks | agent | T-04 | done |
| T-06 | Bring-up diagnostics: stacks, heap, ADC timing | agent | T-05 | done |
| T-07 | Small STM32 cleanups | agent | T-06 | done |
| T-08 | Scale-less shots from the pump flow estimate | agent | none | done |
| T-09 | Run the native tests through PlatformIO | agent | none | done |
| T-10 | Read the machine facts | agent, owner at the machine | none | done |
| T-11 | Back up both boards | agent, owner at the machine | T-10 | skipped by the owner |
| T-12 | Controller bring-up, mains unplugged | agent, owner at the machine | T-04, T-05, T-06, T-10, T-11 | done |
| T-13 | Display link bring-up, mains unplugged | agent, owner at the machine | T-01, T-02, T-11, T-12 | done |
| T-14 | Mains tests, staged | owner, agent assists | T-12, T-13 | deferred by the owner (2026-12-07); the machine already runs on mains (L-159) |
| T-15 | Fault post-mortem across the reset; unused interrupt vectors | agent | T-06 | done |
| T-16 | Keep upstream's workflows from running on the fork | agent | none | done by T-38 (2026-12-08) |
| T-17 | Make the controller's log never wait for the USB host | agent | T-06 | done |
| T-18 | Pace the serial `S` status dump so the non-blocking log keeps all of it | agent | T-17 | done |
| T-19 | Seed the thermocouple filter; 115200 baud fallback for the display link | agent | none | done |
| T-20 | End a running brew when the controller link drops | agent, owner at the machine | T-13 | done |
| T-21 | Shot history on the module's SD reader | agent, owner at the machine | T-13 | deferred by the owner (2026-12-07) |
| T-22 | Version stamp for untagged builds | agent | none | done (2026-12-07; no tags, D-14) |
| T-23 | Upstream-merge runbook | agent | T-22 | done (2026-12-08; `UPSTREAM.md`, upstream `27fe64d` merged; not on the machine) |
| T-24 | Update the BlackPill through the module | - | - | moved to side quest [SQ-02](side-quests/SQ-02-blackpill-update-through-module.md) (2026-12-07) |
| T-25 | Controller log and console over Wi-Fi (SQ-03 stage 1) | agent | none | done; run on the machine 2026-12-07 (SQ-03 stage 2, L-167) |
| T-26 | Autofill autotune heater wattage from machine profiles | agent | none | done |
| T-27 | Keep PID autotune alive under the STM32 task watchdog | agent, owner at the machine for verification | T-05 | done; verified on mains 2026-12-07 (L-167) |
| T-28 | A machine-profile reload must not undo autotuned PID gains | agent | T-26 | done; not on the module yet |
| T-30 | Bootloader and slot builds (SQ-02 stage 1) | agent, owner at the machine for flashing | SQ-02 stage 0 | done (2026-12-07; bench passed off mains, L-168) |
| T-31 | Receiver and module side of the update (SQ-02 stage 2) | agent | T-30 | done (2026-12-08; built and host-tested, not flashed, L-169) |
| T-32 | Bench the update through the module (SQ-02 stage 3) | agent, owner at the machine | T-31 | done (2026-12-08; benched off mains, both boards at `8edc163`, L-171) |
| T-33 | Test that guards the frozen link against upstream merges | agent | T-31 | done (2026-12-08; host-tested, L-170) |
| T-34 | Release script embeds the controller images; nightly pre-releases (SQ-05 stage 1) | agent | T-32 | done (2026-12-08; dry runs only, nothing tagged or published, L-174, L-177) |
| T-35 | Controller update before the startup mode; rejection note counts every crash | agent, owner at the machine for the bench | T-32; the bench: SQ-05 | built and host-tested (2026-12-08, L-173); update before Brew seen on mains by log (L-180); outputs over SWD and the crash-loop note not yet checked |
| T-36 | Zero-cross count at a power-on with mains | agent, owner at the machine | none | done (2026-12-08; the count works on mains, L-172, L-180) |
| T-37 | The follow-up's `INFO` must not keep a waiting bootloader in update mode | agent | T-35 | built, host-tested and sim-tested (2026-12-09, L-197); bench of a refused `ACTIVATE` pending (owner's batch test) |
| T-38 | Fork CI and image comparison (SQ-06 stage 0) | agent | none | done (2026-12-08; `ci-gate` green, L-175) |
| T-39 | Reviewers, merge gate and the new git workflow (SQ-06 stage 0) | agent, owner at the PC | T-38 | done (2026-12-08; the gate is on, L-183) |
| T-40 | Move the fork's docs to `docs/fork/` (SQ-06 stage 1) | agent | T-39 | open |
| T-41 | Comments that explain why, not history (SQ-06 stage 1) | agent | T-40 | open |
| T-42 | Formatting and static-analysis warnings (SQ-06 stage 1) | agent | T-41 | open |
| T-43 | Split the port into compat, runtime and boot libraries (SQ-06 stage 2) | agent | T-42 | open |
| T-44 | Upstream naming in the fork's code (SQ-06 stage 2) | agent | T-43 | open |
| T-45 | Named constants, one task table, local duplicates (SQ-06 stage 2) | agent | T-44 | open |
| T-46 | Replace the shim's hacks (SQ-06 stage 3) | agent | T-45 | open |
| T-47 | Stubs that tell the truth (SQ-06 stage 3) | agent | T-46 | open |
| T-48 | Fault injection in its own env; diagnostics out of the watchdog path (SQ-06 stage 3) | agent | T-47 | open |
| T-49 | Fewer #ifdefs in upstream's controller and link code (SQ-06 stage 3) | agent | T-48 | open |
| T-50 | The display side as plugins; one OTA sender (SQ-06 stage 3) | agent | T-49, T-35 | open |
| T-51 | Bootloader cleanup (SQ-06 stage 3) | agent | T-45 | open |
| T-52 | Build configuration (SQ-06 stage 4) | agent | T-50, T-51 | open |
| T-53 | Scripts and tests (SQ-06 stage 4) | agent | T-52 | open |
| T-54 | Strict gates, whole-fork review and the bench (SQ-06 stage 5) | agent, owner at the machine | T-53 | open |
| T-55 | Refuse an update while a process runs, and go to standby first (SQ-05 Q4, Q6) | agent | none | proposed (2026-12-08) |
| T-56 | Roll back a module image that does not come up healthy (SQ-05 Q5) | agent, owner at the machine for the bench | T-34 | proposed (2026-12-08) |
| T-57 | Why the module restarted three times after the first on-mains start of `v1.10.0-gaggifree1` | agent, owner at the machine | none | proposed (2026-12-08, L-180, L-212) |
| T-58 | Triage the serious findings of the first whole-fork review | agent | none | done (2026-12-08, L-187) |
| T-59 | Keep the PC's ccache hook in the repo, with a set-up script | agent | none | done apart from the owner's switch of the PC (2026-12-09) |
| T-60 | Test builds as pre-releases, installed by agents over Wi-Fi; no nightly (D-19) | agent | T-34 | open (2026-12-08): code in its pull request; first install on the machine pending |
| T-61 | Turn silent memory and arithmetic errors into faults: MPU guards, division trap, own fault vectors | agent, owner at the machine for the bench | T-15 | built, host-tested and sim-tested (2026-12-08, L-186); bench steps open |
| T-62 | Build the display simulator from a copy of the sources inside WSL | agent | none | done |
| T-63 | `sim.sh shot` says it saved a file it did not write | agent | none | proposed (2026-12-08, T-62) |
| T-66 | A new worktree's second firmware build on Windows compiles everything again | agent | none | done |
| T-68 | `gm.py update` must not turn Brew back on after someone chose Standby | agent | T-60 | done (2026-12-09); not run on the machine |
| T-69 | A latching brew or steam switch left on is no new press when the controller link comes up | agent, owner at the machine for the bench | none | built, host-tested and sim-tested (2026-12-09, L-194); bench steps open |
| T-70 | The bootloader's `INFO` reports a rejection in the boot that wrote it | agent | none | proposed (2026-12-09, T-58) |
| T-75 | Simulate the whole machine, including a controller update through the module (SQ-07 stage 5) | agent | SQ-07 stage 4 | shelved (2026-12-09, owner) |

T-01, T-02, T-04, T-09 and T-10 touch different files and can run in parallel. T-04 to T-07
all touch the STM32 start-up code: run them one after another.

## Cards

### T-01 Build the real web UI into the headless firmware

- **Read:** LEDGER L-136; `scripts/build_webui.sh`; `scripts/embed_webui_pre.py`; `.nvmrc`;
  the `display-headless*` envs in `platformio.ini`.
- **Do:** Run `scripts/build_webui.sh` from Git Bash (it runs `npm ci` and `npm run build` in
  `web/`, gzips the bundle and calls `python3 scripts/embed_webui.py`). `.nvmrc` asks for
  `lts/krypton`; this machine has Node 26, so try it and fall back to the LTS only if the
  build fails. On Windows `python3` may be the Microsoft Store alias; use `python` if so,
  without editing the script. Then rebuild `display-headless-n16r8`.
- **Done when:** `src/display/webassets/web_ui.bin` is no longer the 1-byte stub, the env
  builds, and the new flash size is recorded in LEDGER L-135, PLAN phase 0 and HANDOVER
  section 2.
- **Out of scope:** changing the web app. `src/display/webassets/` is git-ignored: do not
  commit the bundle; commit only the doc updates.
- **Result (2026-12-06):** done. `scripts/build_webui.sh` ran unchanged on Node v26.13.1 (npm 11.20.0, `python3` worked, no fallback to the LTS needed); `web_ui.bin` is 786,236 B (104 assets) and `display-headless-n16r8` builds at 3,085,341 B flash (47.1%) / 83,124 B RAM. Built, not run on hardware.

### T-02 Point web UI updates at the fork; no controller updates

- **Read:** LEDGER L-138 and R-17; `src/display/plugins/WebUIPlugin.h` (`RELEASE_URL`,
  `OTA_DISPLAY_*`), `WebUIPlugin.cpp` (the `GitHubOTA` constructor, `loop()`,
  `handleOTAStart`, the `controllerUpdateAvailable` status field); `lib/OTA/src/GitHubOTA.cpp`;
  `scripts/auto_firmware_version.py`.
- **Facts to respect:** the update check follows `<RELEASE_URL>latest` (or `tag/nightly`) to a
  `.../tag/vX.Y.Z` redirect, parses that tag as semver, and downloads
  `.../download/vX.Y.Z/<asset>`. A version counts as newer by semver. Builds are stamped by
  `git describe --tags --match v*`; this shallow clone has no `v*` tags, so today the stamp is
  empty and every release looks newer.
- **Do:**
  1. Make the release URL and the display asset names overridable by build flags (for
     example `GM_OTA_RELEASE_URL`, `GM_OTA_DISPLAY_FIRMWARE`), defaulting to today's values,
     so stock envs are unchanged.
  2. Keep `-DNIGHTLY_BUILD` in `env:display-headless-n16r8`: it enables the virtual scale
     (D-12), not anything about release channels.
  3. Add a build flag that turns off controller updates (for example
     `GM_OTA_NO_CONTROLLER_UPDATE`): no controller update is offered, reported as available,
     or attempted. The STM32 controller cannot take one (L-137).
  4. In `env:display-headless-n16r8` set the fork's release URL
     (`https://github.com/<fork owner>/gaggimate/releases/`, take the owner from
     `git remote get-url origin`), an asset name unique to this build (for example
     `display-headless-n16r8-firmware.bin`), and the no-controller-update flag.
  5. Make builds carry a real version: propose a tag scheme for the fork (it must be
     `v<major>.<minor>.<patch>`, optionally `-suffix`, and must sort above the build it
     replaces) and write it into STM32-PORT.md or a short `RELEASES.md`. Ask the owner before
     creating any tag; do not push tags.
- **Done when:** the three envs build; the stock `display-headless-8m` binary is unchanged in
  size; the strings in the n16r8 binary show the fork URL and the new asset name; R-17 is
  updated (fixed in firmware, waiting for T-03 releases).
- **Out of scope:** publishing releases (T-03).
- **Result (2026-12-06):** done. Flags `GM_OTA_RELEASE_URL`, `GM_OTA_DISPLAY_FIRMWARE`, `GM_OTA_DISPLAY_FILESYSTEM` (read in `WebUIPlugin.h`) and `GM_OTA_NO_CONTROLLER_UPDATE` (read in `GitHubOTA.h`); defaults are today's values. `env:display-headless-n16r8` sets the fork URL (owner from `git remote get-url origin`), `display-headless-n16r8-firmware.bin` and the no-controller flag. The controller path is shut in `GitHubOTA.cpp` (:60, :76, :84, :107, :216) and `WebUIPlugin.cpp` (:86, :309-316). Sizes before and after: n16r8 3,085,341 B / 83,124 B to 3,081,789 B / 83,124 B; `display-headless-8m` 3,074,077 B / 82,652 B, unchanged; `controller` 735,153 B / 61,812 B and `controller-stm32-blackpill` 153,404 B / 23,172 B, unchanged. The n16r8 image holds the fork URL and the new asset name and no upstream URL. Tag scheme (`v2.<minor>.<patch>`, first tag `v2.0.0`) is a proposal in `RELEASES.md` (LEDGER Q-15); nothing was tagged or pushed. R-17 is fixed in firmware (L-145). Built, not run; the fork has no release yet, so the check offers nothing until T-03.

### T-03 Release pipeline on the fork

- **Read:** T-02's result; `.github/workflows/build.yml` and `build-nightly.yml` (how upstream
  builds and names release assets).
- **Do:** Add a way to publish a fork release that carries
  `display-headless-n16r8-firmware.bin` (the asset name T-02 chose) and, for manual DFU
  flashing, the `controller-stm32-blackpill` `firmware.bin`. Either a workflow that runs only
  on the fork (guard it on the repository name so it never runs upstream) or a local script
  using `gh release create`. Document the steps in the file T-02 created.
- **Done when:** the workflow or script exists and is dry-run checked (workflow syntax, or the
  script run with no publishing). Then ask the owner whether to publish a first release; a
  release on the public fork is public.
- **Out of scope:** changing upstream's workflows' behaviour for upstream.
- **Result (2026-12-06):** done; **nothing tagged, pushed or published**. `scripts/release_fork.sh <tag>` (bash, local; no workflow) stages `display-headless-n16r8-firmware.bin` and `controller-stm32-blackpill-firmware.bin` in `out/fork-release/<tag>/` and runs `gh release create <tag> --repo <origin's owner/repo> --verify-tag --latest ...`. It refuses unless the tag is `v2.<minor>.<patch>`, is on HEAD and on origin, the tree is clean, `git describe` equals the tag, the image carries the tag, the fork's release URL and asset name and no upstream URL, `web_ui.bin` is not the 1-byte stub and is fully embedded (link map), and the STM32 file is a Cortex-M image under 512 KiB; it refuses origin = `jniebuhr/gaggimate`, never overwrites a release, and a real run asks for the tag to be typed on a terminal. `--dry-run` prints the command; `--dry-run --ignore-tag-state` shows the rest before a tag exists; `--build` builds first; `--draft` creates an unpublished draft. Steps are in RELEASES.md section 4. Dry-run at HEAD `765382d`: without the override 5 checks fail (no tag, dirty tree, empty `git describe`, tag not on origin, image not stamped) and nothing is staged; with it everything else passes and the `gh` command is printed; synthetic images were refused for an upstream URL, a non-Cortex-M controller file, a `v2.0.0-1-g...` stamp and the stub. `--build --skip-web` ran the PlatformIO build (up to date, sizes unchanged). Not run: a real publish, a build from a tagged commit. Finding: Actions are enabled on the fork, so pushing a `v*` tag starts upstream's `build.yml` there (expected to fail at the upload step, read from the files, not observed): T-16. **Owner decision (Q-15):** publish a first release, and as which tag (proposal `v2.0.0`).

### T-04 Force outputs off in the STM32 fault paths

- **Read:** STM32-PORT.md sections 5 to 7 (review finding 3), R-16, R-07; `src/controller/main.cpp`;
  `ports/stm32/stm32_compat/src/esp_compat.h/.cpp`; the STM32duino core's fault handlers and
  `Error_Handler` (under `%USERPROFILE%\.platformio\packages\framework-arduinoststm32`).
- **Do:** Make every fault path drive heater (PA15), SSR2 (PA8), pump (PA1) and valve (PC13)
  to their off level before it blinks, spins or resets: HardFault, MemManage, BusFault,
  UsageFault, NMI, `Error_Handler`, a failed `configASSERT`, FreeRTOS stack-overflow and
  malloc-failed hooks if enabled. Write the pins through registers (GPIO BSRR), not through
  Arduino calls, because the fault may have broken the heap or the scheduler. Take the pins
  from `GAGGIUINO_V3_CONFIG` or one shared constant, not a second hand-typed list.
- **Done when:** builds; the map file shows the new handlers replacing the core's weak ones;
  STM32-PORT.md section 7 finding 3 and R-16 updated. Not run on hardware (say so).
- **Out of scope:** the task watchdog (T-05).
- **Result (2026-12-06):** done, built, **not run on hardware**. Every listed path, plus `_exit()`
  where `abort()` ends, calls `gm_failsafe_stop()` (`src/controller/stm32_failsafe.cpp`) with the
  pins from `GaggiuinoV3Outputs.h`; stack-overflow check 2 and the malloc-failed hook are now on.
  Three of the replaced handlers were the FreeRTOS library's strong ones, not the core's weak
  ones (L-142). STM32 153,404 B / 23,172 B; stock `controller` 735,153 B / 61,812 B;
  `display-headless-n16r8` unchanged (L-143). Unused interrupt vectors are not covered (T-15).

### T-05 Watchdog that checks the control tasks

- **Read:** STM32-PORT.md section 5 (watchdog row) and section 7; `src/controller/main.cpp`;
  the controller's task setup in `lib/GaggiMateController/src/GaggiMateController.cpp` and
  the peripherals that run their own tasks (heater, thermocouple, ADC, pump).
- **Do:** Replace "the loop task reloads `IWatchdog`" with a checkpoint scheme: each critical
  task (at least loop, heater control, thermocouple read, ADC) marks itself alive, and the
  watchdog is reloaded only while every mark is fresh. Keep it inside `GM_PLATFORM_STM32`
  code or `ports/stm32`, and keep the ESP32 path untouched. If the freshness logic can be
  pure, put it in a header with host tests under `test/`.
- **Done when:** builds; host tests (if any) pass with the method in LEDGER L-129; STM32-PORT.md
  sections 5 and 7 and R-16 updated.
- **Out of scope:** changing the control code's timing.
- **Result (2026-12-06):** done, built, **not run on hardware**. Loop, heater, thermocouple, ADC and pump tasks
  each call `gm_task_alive()` once per pass (a tick read and one 32-bit store, under `GM_PLATFORM_STM32`); a
  supervisor task at the top priority (`src/controller/stm32_task_watchdog.cpp`) checks the marks every 100 ms with
  the pure rules in `ports/stm32/stm32_compat/src/gm_task_watchdog_logic.h` and is now the only one that reloads
  `IWatchdog` (2 s nominal, started in `setup()`). Timeouts 2, 2, 1, 2 and 1 s; start-up gets 15 s, then a task that
  has not marked yet gets its own timeout. A stale mark calls the T-04 stop at once (`GM_FAULT_TASK_STALL`, task in
  `gm_stalled_task`). Host tests: 20 pass, 8 mutations of the rules each caught (L-147). STM32 153,716 B / 23,196 B;
  stock `controller` 735,153 B / 61,812 B; `display-headless-n16r8` unchanged. New trade: an ADC that does not answer
  at boot now ends in a stop and reset instead of running without pressure (L-147).

### T-06 Bring-up diagnostics: stacks, heap, ADC timing

- **Read:** STM32-PORT.md sections 2 and 6.
- **Do:** Behind a build flag that is on in `env:controller-stm32-blackpill` for now, log
  every 10 s or so over USB CDC: each task's stack high-water mark, free heap and its
  low-water mark, the main-stack (MSP) margin if it can be measured cheaply, and the ADC
  scheduling numbers (conversions per second, late wake-ups). Keep the log short enough not
  to load the CDC port.
- **Done when:** builds; STM32-PORT.md says what the lines mean and what values would be a
  problem; T-12 can use them.
- **Result (2026-12-06):** done, built, **not run on hardware**. Flag `-DGM_STM32_DIAG`, set in
  `env:controller-stm32-blackpill`. A task `diag` (`src/controller/stm32_diag.cpp`, priority 0, not in the
  watchdog's list) writes one record of 7 or 8 short lines every 10 s while a terminal has the port open: `sys`
  (record number, uptime, main stack margin, task count, dropped lines), `heap` (free, total, smallest seen,
  never-used top), `adc` (conversions and wake-ups per second, wake-ups later than 1 ms, longest lateness, stalls,
  errors), `gap` (the longest time between each watched task's marks) and `stk` (every task's least free stack).
  It never waits for USB: a line is written only if the 127-byte queue has room, checked and written in one critical
  section (`write()` in `stm32_diag.cpp`), else retried 4 times and dropped. Fields and problem values:
  STM32-PORT.md section 10; facts L-148, L-149; risk R-22. Host tests `test/test_diag_logic` (10, 6 mutations caught).
  STM32 156,140 B / 23,532 B (+2,424 B / +336 B); stock `controller` 735,153 B / 61,812 B; `display-headless-n16r8`
  unchanged. Found on the way: the USB queue is 127 B and `gm_log` can spin on it (L-149): card T-17.

### T-07 Small STM32 cleanups

- **Do:** (1) Drop the UART OTA receiver from the STM32 build, since every update is refused
  (about 9 KB of RAM, STM32-PORT.md section 2). (2) Remove the ambiguous `Wire1.begin`
  overload warning in the shim (STM32-PORT.md section 6). (3) Check whether `USB_PRODUCT`
  and `USB_MANUFACTURER` in the env reach the binary at all (the product string was not found
  in `firmware.bin` on 2026-12-06); fix or remove.
- **Done when:** builds with fewer warnings; RAM figure updated everywhere it appears.
- **Result (2026-12-06):** done, built, **not run on hardware**. (1) The UART OTA receiver is dropped from the STM32 build:
  `scripts/stm32_sources.py` leaves out `UartOtaReceiver.cpp` and `lib/NanoPbComm/src/uart/UartOtaReceiverStm32.cpp`
  (`begin()`, whole file under `GM_PLATFORM_STM32`) registers a handler on the OTA channel that answers from the link's own thread:
  no task, queue, buffers or state (`UartOtaReceiver.h` declares the small class under the same flag). The display still gets the
  answers it got before (`BEGIN` -> `BEGIN_FAILED` value 1, short `BEGIN` -> `MALFORMED`, `DATA` and `END` -> `BAD_STATE`, `ABORT` ->
  `OK`, anything else silence), so its updater ends with "Controller refused the update" instead of waiting out its retries; the
  table is `lib/NanoPbComm/src/uart/UartOtaRefusal.h`, host test `test/test_uart_ota_refusal`: 9 pass, 8 mutations caught (the
  match with the old receiver is read from its source, not run). The receiver's own source is untouched because the stock
  `controller` grew by 4 B when an `#ifdef` shifted its log lines (L-150). (2) `Wire1.begin` in the shim is now
  `(uint8_t, uint8_t, uint32_t)`, an exact match: the two ambiguity warnings are gone (clean build: 28 warning lines before, 26
  after; the rest are 25 VL53L0X `boolean` and one newlib `#warning`, none ours). (3) `USB_PRODUCT` and `USB_MANUFACTURER` never
  reached the binary: the core reads `USB_PRODUCT_STRING` and `USB_MANUFACTURER_STRING` (`usbd_desc.c`); the env now sets those,
  and `firmware.bin` holds "GaggiMate STM32 controller" and no longer the defaults (searched before and after). STM32 154,340 B /
  21,604 B (-1,288 B / -2,064 B static RAM, and 8 KB of heap, a 6 KB task stack and a 2 KB queue, not taken at start-up; 151,956 B /
  21,260 B without the diagnostics); stock `controller` 735,153 B / 61,812 B; `display-headless-n16r8` 3,081,789 B / 83,124 B. Facts:
  L-150.

### T-08 Scale-less shots from the pump flow estimate (owner confirmed 2026-12-06)

**Done 2026-12-06:** `NIGHTLY_BUILD` gates only the virtual scale in this tree, so
`-DNIGHTLY_BUILD` was added to `env:display-headless-n16r8`; builds at 2,294,425 B flash,
83,124 B RAM (L-141, D-12). Accuracy is checked in T-14.

- **Read:** LEDGER L-141 and L-140; `src/display/core/Controller.cpp` (every `NIGHTLY_BUILD`
  block); `Controller.h`.
- **Do:** Upstream's "virtual scale" (weight from the controller's pump flow estimate) exists
  only in builds with `-DNIGHTLY_BUILD`. List everything that flag changes. If it only gates
  the virtual scale, add it to `env:display-headless-n16r8`; otherwise add a narrower flag that
  enables just the virtual scale.
- **Done when:** builds; L-141 updated with what was enabled; the owner knows that the
  estimate's accuracy on this machine is unknown until T-13 or T-14.

### T-09 Run the native tests through PlatformIO (optional)

- **Read:** LEDGER L-129; `[env:native]` in `platformio.ini`; `test/`.
- **Do:** Get a host C++17 compiler that PlatformIO's native platform will use on this
  Windows machine (for example MSYS2 MinGW-w64 GCC on PATH), without changing the env, and
  run `python -m platformio test -e native`. Ask the owner before installing anything
  system-wide.
- **Done when:** results recorded in L-129 and HANDOVER section 2; failures listed, not fixed
  (fixes become new cards).
- **Result (2026-12-06):** done; no failure, so no new card. The owner approved a system-wide host compiler: `winget install
  BrechtSanders.WinLibs.POSIX.UCRT` (GCC 16.2.0, MinGW-w64, UCRT, POSIX threads; `g++` and `gcc` in
  `%LOCALAPPDATA%\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe\mingw64\bin`, added to the **user** PATH, so only new shells see it). `[env:native]` is unchanged.
  `python -m platformio test -e native` (PlatformIO Core 6.2.0, `PYTHONUTF8=1`, about 18 s): **14 of 15 suites pass, 185 test
  cases, 0 failed**; all seven suites that were compiled by hand with zig pass (`test_board_check` 18, `test_task_watchdog` 20,
  `test_diag_logic` 10, `test_usb_log_logic` 14, `test_uart_ota_refusal` 9, `test_postmortem_logic` 30, `test_log_backlog` 8),
  and so do `test_autotune_simc` 5, `test_button_handler` 13, `test_heater_coordinator` 29, `test_ota_download` 23,
  `test_puckflow_latch` 2, `test_shot_log_layout` 1 and `test_simple_pid_rate` 3. **Not runnable on Windows:**
  `test_ota_loadtest` fails to build (`arpa/inet.h` missing: it needs POSIX sockets); it runs on Linux through
  `scripts/ota_testbench.sh` (`ota-testbench.yml`, off on the fork). Not a defect, so not a card. Details in LEDGER L-129.

### T-10 Read the machine facts (owner at the machine)

- **Read:** PLAN phase 1; LEDGER Q-01, Q-05, Q-11, Q-12, Q-13.
- **Do:** Walk the owner through, machine unplugged and opened only as far as needed: the U4
  marking (ADS1015 or ADS1115); whether the BlackPill's USB-C, BOOT0 and NRST can be reached
  installed; the pressure transducer range set in Gaggiuino; what is on J9 SSR2; that the
  headless module's wiring matches L-135 (pins, not wire colours); which Gaggiuino files
  (STM32 release, headless loader and images) are in use and where copies are kept.
- **Done when:** the questions are answered in the ledger. If U4 reads ADS1115, remove
  `-DGM_ADC_ADS1015` from `env:controller-stm32-blackpill`, rebuild, and update R-02.
- **Result (2026-12-06, done):** answered from the owner's replies, Gaggiuino's legacy source and its docs (L-154),
  without opening the machine. Q-12: the BlackPill's USB-C is reachable, and its ST-Link makes BOOT0 and NRST moot. Q-13:
  the exact Gaggiuino versions do not matter to the owner, and no settings were changed. Q-01: U4 was not read; the owner
  says assume ADS1015, and the boot check confirms it at the first T-12 boot. Q-05: the owner says assume nothing on SSR2
  (single-boiler). Q-11: the Gaggiuino-specified 12 bar sensor; GaggiMate defaults to 16, so set 12 at T-13. The module's
  wiring is taken from the owner's own issue diagram (L-135); not re-checked by eye.

### T-11 Back up both boards (owner at the machine)

- **Read:** PLAN phase 3 and section 6; LEDGER R-21, L-134.
- **Do:** With the J1 cable unplugged at the module, connect the module over USB and read its
  full 16 MB flash with esptool (PlatformIO's copy: `python -m esptool`, or the one under
  `%USERPROFILE%\.platformio\packages\tool-esptoolpy`). Verify the file is 16 MiB and read it
  twice to compare hashes. Optionally read the BlackPill over DFU (`dfu-util -U`); it may be
  read-protected. Store backups and the Gaggiuino files **outside the repo** in a folder the
  owner chooses: the module image can hold Wi-Fi credentials.
- **Done when:** the backup files and their SHA-256 are listed in a note outside the repo, and
  R-21 says where (folder only, no secrets).
- **Result (2026-12-06): skipped by the owner.** No backups; the owner accepts reinstalling Gaggiuino from its releases as
  the rollback (R-21, Q-13).

### T-12 Controller bring-up, mains unplugged (owner at the machine)

- **Read:** PLAN phase 4; STM32-PORT.md sections 6 to 8 and 11; LEDGER L-129, R-03, R-07, R-16.
- **Do:** Machine unplugged from mains. Power the board from the BlackPill's USB-C: Gaggiuino's own PCBv3
  bench test does exactly that, headless module included (`guides-stm32/pcb-guide.md`), so the meter check is dropped; a
  pressure reading near 0 bar confirms the 5 V rail. Flash over the ST-Link already wired to the BlackPill
  (`upload_protocol = stlink`; leave its 3.3 V wire off while the USB-C is in). Capture the USB log to a file. Check: hardware
  check passes, no restart loop, thermocouple at room temperature and its fault when
  unplugged, pressure about 0 bar, brew and steam switches, the hardware scale reporting
  "not detected" (no scale fitted, L-140). Read the T-06 diagnostics and record stack and heap
  margins and ADC timing. After any restart read the `[boot]` report (STM32-PORT.md section 11). Flash the T-15 test build
  once with each fault (`GM_STM32_TEST_FAULT=1`, `=2`), check the outputs go off and the report names the fault, then flash
  the normal build again.
- **Done when:** the PLAN phase 4 gate holds and the results are in the ledger. Code changes
  found necessary become new cards.
- **Result (2026-12-06, done):** flashed over the ST-Link; boots clean (`hardware verified`, ADS1015 confirmed, no restart loop);
  thermocouple 22.25 C, pressure 0.00 bar (clamped), both switches register, no scale; idle stacks, heap and ADC timing
  recorded; both fault builds stopped, reset and reported as designed; normal build back on. Skipped by the owner: the
  thermocouple open-circuit test. Moved to T-13: seeing the outputs go off at a stop (no display, so they were already
  off). Keep the BlackPill's USB-C plugged directly into the PC: through a hub, Windows once failed to re-detect it after a
  watchdog reset. Details in LEDGER L-155. No code change needed, so no new card.

### T-13 Display link bring-up, mains unplugged (owner at the machine)

- **Read:** PLAN phase 5; LEDGER L-135, L-136, R-19, R-20; STM32-PORT.md section 9, step 4 (115200 baud fallback, T-19).
- **Do:** J1 unplugged at the module, flash `display-headless-n16r8` over USB (firmware and,
  for a first install, the filesystem image as the upstream flashing docs describe for
  headless). Replug J1. Bring up Wi-Fi (AP `4.4.4.1`, login on the module's serial log), check
  live temperature and pressure in the web UI, set the transducer range (Q-11) and the alt
  relay function (Q-05), check whether shot history goes to the SD card, and do the link-loss
  test (J1 pulled, outputs stopped within 20 s per the controller log). **From T-12:** with the link up
  and the heater commanded on (mains unplugged; the SSR's input LED shows it), flash the controller's `GM_STM32_TEST_FAULT=1`
  build once and confirm the output drops at the stop, then flash the normal build again (L-155).
- **Done when:** the PLAN phase 5 gate holds and the results are in the ledger.
- **Result (2026-12-06, done):** module erased and flashed over its CH343 port (COM3); not locked (no secure boot, no flash
  encryption). Link up on UART at 460800 with TX 17 / RX 18; web UI on the AP showed live temperature and pressure; owner set
  Pressure Sensor Rating 12 and SSR2 None. Valve output driven off at a deliberate stop (SWD poll); link loss (module held in
  reset) stopped the heater after 19.9 s. **SD card failed to start** (R-19, T-21). **Found:** a link drop puts the module in
  Standby but leaves a running brew active, which re-commands the valve after the reconnect (T-20). `intelhex`, which esptool needs, was missing from the PC's Python; it and esptool's other packages were installed on 2026-12-07 (L-160). LEDGER L-157.

### T-14 Mains tests, staged (owner, agent assists)

- **Read:** PLAN section 3 and phase 6; LEDGER R-04, R-08, R-16.
- **Do:** The owner runs PLAN phase 6 step by step. The agent prepares the checklist, keeps
  the controller log running on the PC, reads it after each step and records results. The
  agent never tells the owner to skip a step or a safety condition.
- **Also:** pull a few weight-target shots into a cup on a kitchen scale and compare with the
  virtual scale's final weight (L-141). Record the error; if it is large, that becomes a
  new card.
- **Done when:** the PLAN phase 6 gate holds; PSM tuning (if any) and the virtual-scale
  error are recorded; HANDOVER says the machine runs GaggiMate.

### T-15 Fault post-mortem across the reset; unused interrupt vectors

- **Read:** STM32-PORT.md sections 6 and 7 (finding 3); LEDGER L-142, L-143;
  `src/controller/stm32_failsafe.cpp`.
- **Do:** (1) In `gm_failsafe_stop()`, after the outputs are off, keep the reason (for
  exceptions also the stacked PC and LR and the fault status registers) where it survives a
  watchdog reset without heap or kernel, for example an RTC backup register, and log it with
  the RCC reset flags at the next boot over USB CDC. Today the reason is lost at the reset, so
  a fault during T-12 shows only as a restart. (2) Decide whether to point the unused interrupt
  vectors at the fail-safe (each is a weak alias of the startup file's `Default_Handler`, so
  each needs its own definition) or record why not.
- **Done when:** builds; the outputs are still driven off before anything else in the stop;
  T-12 has a way to trigger one fault on purpose (a build flag, off by default); STM32-PORT.md
  updated.
- **Result (2026-12-06):** done, built, **not run on hardware**. Every stop masks interrupts and drives the outputs off first, as
  before, then writes a 17-word record into the RTC backup registers BKP0R to BKP16R (`gm_postmortem_record()`,
  `src/controller/stm32_postmortem.cpp`): reason, IPSR, stacked PC and LR and EXC_RETURN for an exception (else the caller's
  address), CFSR, HFSR, MMFAR, BFAR, the stalled task (`gm_stalled_task`) or the overflowing task's name, uptime, stop and boot
  counts, a seen flag, magic and checksum; no heap, no kernel, interrupts masked, frame and name read only if they lie in RAM. The
  fault vectors now run the stop on a 512-B fault stack so the stacked frame stays intact. `setup()` reads and clears the RCC reset
  flags and the record; a priority-0 task `postmortem` sends `[boot] reset=...`, `stop=...` and for exceptions the registers each
  time a terminal opens the port (DTR), a whole line or nothing per try; the first time the stop line is queued the record is
  marked seen and the next boot clears it, so a stop in a boot without a terminal is reported in a later one (L-151). Test faults
  for T-12: `-DGM_STM32_TEST_FAULT=1` (read of 0x60000000, HardFault) or `=2` (loop task blocks, task stall), via
  `PLATFORMIO_BUILD_FLAGS`, 20 s after a boot that found no record; absent from the normal build (STM32-PORT.md section 11).
  Unused vectors: decided to point them at the stop; the 32 that resolved to `Default_Handler` are strong aliases of
  `gm_unused_vector` (reason 12); nothing in the build defined any of them, and afterwards no vector-table entry points at
  `Default_Handler` and every other entry is unchanged (L-152). Host tests `test/test_postmortem_logic`: 30 pass, 12 mutations each
  caught. STM32 156,604 B / 22,396 B (+2,264 B / +792 B); stock `controller` 735,153 B / 61,812 B; `display-headless-n16r8`
  unchanged.

### T-16 Keep upstream's workflows from running on the fork (proposed)

- **Read:** RELEASES.md section 4 ("Pushing the tag also starts upstream's workflows on the
  fork"); `.github/workflows/*.yml`.
- **Do:** Found by T-03. Actions are enabled on the fork, so `build.yml` (on `v*` tags),
  `build-nightly.yml` (on pushes to `master`), `ota-testbench.yml` and `check.yml` (on every
  push) and `pr-flash.yml` (on pull requests) run there; the first two need secrets the fork
  lacks, the others only cost minutes. Decide with the owner: disable Actions in the fork's
  settings (owner's click, nothing in the repo), or add
  `if: github.repository == 'jniebuhr/gaggimate'` to the jobs of the upstream workflows (no
  change for upstream, but it edits upstream's files, which makes later merges from upstream a
  little noisier).
- **Done when:** a pushed test branch and a pushed tag start no job on the fork, or the owner
  has chosen to leave it and RELEASES.md says so. Do not push anything without the owner.
- **Folded into T-38 (2026-12-08, SQ-06):** the owner chose PRs and CI on the fork (D-15); T-38 turns Actions back on and disables upstream's publishing workflows with `gh workflow disable`, so upstream's files stay unedited.
- **Done (2026-12-08, T-38):** Actions are on; `build.yml`, `build-nightly.yml` and `pr-flash.yml` are `disabled_manually`; upstream's workflow files are unedited (RELEASES.md section 4).
- **Paused (2026-12-06):** at the owner's request Actions were turned off for the whole fork
  (`gh api -X PUT repos/<fork>/actions/permissions -F enabled=false`; read back
  `enabled: false`; the fork had never run a workflow). Nothing in the repo changed. The card
  stays open: before the first release, turn Actions back on (`-F enabled=true`) and pick the
  per-job guard or leave them off.

### T-17 Make the controller's log never wait for the USB host

- **Read:** STM32-PORT.md section 10; LEDGER L-149 and R-22; `gm_log` in
  `ports/stm32/stm32_compat/src/esp_compat.cpp`; `write()` in `src/controller/stm32_diag.cpp`.
- **Do:** Found by T-06. `gm_log` checks only that a host has the port open, then calls `Serial.println`,
  which spins while the 127-byte transmit queue is full. Give it the room check the diagnostics use (write the
  line only if `Serial.availableForWrite()` covers it, check and write in one critical section, else drop the
  line and count it). Consider raising `CDC_TRANSMIT_QUEUE_BUFFER_PACKET_NUMBER` in the env so 192-byte lines
  fit (64 B of RAM per packet). Keep the change inside `ports/stm32`.
- **Done when:** builds; a control task's log call returns at once with a host that never reads (shown by the
  code and the disassembly, or a host test if the room check can be made pure); STM32-PORT.md section 6, L-149 and
  R-22 updated.
- **Result (2026-12-06):** done, built, **not run on hardware**. One function, `gm_usb_try_write()`
  (`ports/stm32/stm32_compat/src/esp_compat.cpp:40-54`), now does every write to the USB port: under one critical section
  (`taskENTER_CRITICAL_FROM_ISR`, valid in a task, an interrupt or before the scheduler) it tests `Serial.dtr()` and that
  `Serial.availableForWrite()` covers the whole line, and only then calls `USBSerial::write()`; else it returns and the caller
  drops the line. `gm_log` (`esp_compat.cpp:56-79`) formats outside the section, appends CR LF in the same buffer (one write
  instead of `println`'s two), counts a drop (`gm_log_dropped()`, `ldrop=` in the diagnostics' `sys` line) and never waits; a
  line longer than the free room is dropped whole. The diagnostics' `write()` (`stm32_diag.cpp:123-137`) uses the same helper and
  keeps its 4 retries. The room rule and the line framing are pure (`gm_usb_log_logic.h`), host test `test/test_usb_log_logic`: 14
  pass, 8 mutations each caught. The env sets `-DCDC_TRANSMIT_QUEUE_BUFFER_PACKET_NUMBER=4` (255 B usable, +128 B) so the
  longest line (193 B) fits an empty queue; a `static_assert` ties it to the line buffer. Disassembly: `USBSerial::write()` has
  one caller in the image, `gm_usb_try_write()`, behind the room check. The core's `Print` and its blocking debug-UART `_write` fell
  out of the link, so the shim now defines a discarding `_write` (newlib needs one). Warnings 28 before and after (the same 28:
  VL53L0X `boolean`, two `Wire1.begin` overloads, one newlib `#warning`). STM32 155,628 B / 23,668 B (-512 B / +136 B; 153,228 B /
  23,324 B without the diagnostics); stock `controller` 735,153 B / 61,812 B; `display-headless-n16r8` 3,081,789 B / 83,124 B,
  both unchanged. Cost found: a burst of lines faster than the host drains loses all but the first 255 B, which hits the `S`
  serial command (about 35 lines in a row): card T-18.

### T-18 Pace the serial `S` status dump

- **Read:** LEDGER L-149; `handleSerialCommand` in `lib/GaggiMateController/src/GaggiMateController.cpp` (the `S` branch).
- **Do:** Found by T-17. The `S` command prints about 35 `ESP_LOGI` lines in one burst from the loop task. Since T-17 a line that
  does not fit the 255-byte USB queue is dropped, so on a working terminal only the first few lines of the dump survive. Without
  waiting for the host in any task: print the dump over several loop passes (a few lines per pass, the loop already sleeps 250 ms),
  or drop the command from the STM32 build if T-12 shows the `[diag]` records are enough. Keep it behind `GM_PLATFORM_STM32`;
  the ESP32 firmware prints the dump as before.
- **Done when:** builds; the dump arrives whole on a terminal that reads (bench, T-12), or the command is removed from the STM32
  build and the docs say so; the stock `controller` stays at 735,153 B / 61,812 B.
- **Result (2026-12-06):** done, built, **not run on hardware** (that the dump arrives whole is for T-12 to see). The dump is 26
  lines, up to about 1.4 KB, in the V3 config (not 35). Under `GM_PLATFORM_STM32` the `S` branch opens and closes a burst
  (`gm_log_burst_begin()`/`_end()`, `esp_compat.h`); meanwhile `gm_log` puts the loop task's finished lines into a 2,048-B backlog
  instead of the USB queue, and the loop task calls `gm_log_burst_send()` after every pass (`src/controller/main.cpp`), which
  queues whole lines through `gm_usb_try_write()` until one does not fit and returns: 3 or 4 lines per 250-ms pass, about 2 s for
  the dump, no task waits, the loop's mark is not delayed. The loop task's later lines queue behind the backlog until it is empty;
  other tasks' lines go out directly as before. Host test `test/test_log_backlog`: 8 pass, 6 mutations each caught (L-153). STM32
  157,012 B / 24,460 B (+408 B / +2,064 B); stock `controller` 735,153 B / 61,812 B; `display-headless-n16r8` unchanged.

### T-19 Seed the thermocouple filter; 115200 baud fallback for the display link

- **Read:** LEDGER L-156; `Max31855Thermocouple::loop()`; STM32-PORT.md section 9.
- **Do:** Found by comparing with the other STM32 port of GaggiMate (L-156), at the owner's request. (1) Upstream's thermocouple
  filter starts at 0, so after a reset with a hot boiler the heater sees a cold one for about 3 s; under `GM_PLATFORM_STM32`, take
  the first valid sample as it is. (2) That port runs the J1 link at 115200 because 460800 failed there; write the fallback into
  STM32-PORT.md section 9, step 4, for T-13.
- **Done when:** builds; host test of the filter passes and catches mutations; stock `controller` code and data unchanged.
- **Result (2026-12-06):** done, built; on the bench controller since the T-13 build (L-157), booted normally there, and a hot
  restart, the only case where it differs from upstream, has not been seen. The window is small in practice: a controller restart
  drops the link, the module then goes to Standby (heater target 0, by design, L-157), so heating resumes only when the owner leaves
  Standby, normally after the filter has settled; the change is defensive. `ThermocoupleFilter.h` (pure) and a `filterSeeded` flag in
  `Max31855Thermocouple`, both under `GM_PLATFORM_STM32`. Host test `test/test_thermocouple_filter`: 5 pass; 5 of 6 mutations
  caught, the sixth (0.8 written as 1 - 0.2) gives the same float. STM32 157,028 B / 24,460 B (+16 B / 0 B), no new warnings;
  stock `controller` 735,153 B / 61,812 B, `firmware.bin` before and after differs only in the embedded ELF hash and the image
  checksum (65 B, STM32-PORT.md section 3); `display-headless-n16r8` unchanged (3,081,789 B / 83,124 B). The baud fallback is documentation only: T-13
  makes the change if 460800 drops frames.

### T-20 End a running brew when the controller link drops (was "re-apply targets after a restart")

- **Read:** LEDGER L-157 (restart finding, corrected); `src/display/core/Controller.cpp` `onConnectionChanged` (lines 285 to 302),
  `activateStandby()` and `deactivate()` (1275, 1378), `updateControl()` (1099 on).
- **Problem:** on a link drop the module calls `setMode(MODE_STANDBY)`, which leaves a running brew active. After the reconnect it
  commands that brew's valve and, in a profile phase with a target, its pump again, while the UI shows Standby. The heater stays
  off (Standby target), which is upstream's intended, safe part and is kept. The first version of this card blamed a lost setpoint
  at controller start-up; the module's own 5 s settle re-send covers that gap.
- **Do (owner's decision first):** end the process on a link drop, e.g. `activateStandby()` in place of `setMode(MODE_STANDBY)`,
  and check what `deactivate()` does while disconnected (`afterDeactivate()` sends a command that will fail and request a re-send;
  a shot in progress is recorded as ended). Shared upstream display code, so BLE displays change too.
- **Done when:** on the bench, a brew started in the web UI, then a controller reset over the ST-Link: after the reconnect the valve
  and pump outputs stay off (SWD) and the UI shows Standby with no brew running; host or sim tests cover it if the sim can.
- **Note (T-19):** the seeded thermocouple filter matters once heating resumes soon after a hot restart (the owner selecting Brew).
- **Result (2026-12-06, done):** the owner chose to end the brew. `onConnectionChanged` calls `activateStandby()` in place of
  `setMode(MODE_STANDBY)`. Bench: brew running (heater and valve on), controller reset over the ST-Link, the four outputs stayed
  off for 45 s (SWD), where before the valve came back about 11 s after boot. No automated test (no SDL2 sim here, no host tests
  for the display controller). LEDGER L-158.

### T-21 Shot history on the module's SD reader (proposed)

- **Read:** LEDGER L-135, L-157, R-19.
- **Do:** first have the owner reseat or check the SD breakout's wiring (past cabling trouble). If the card still fails in 1-bit
  SD_MMC mode, read it in SPI mode (CS 10, MOSI 11, SCK 12, MISO 13), the mode the breakout and Gaggiuino use, behind a build flag in
  `env:display-headless-n16r8` only.
- **Done when:** a shot of 15 s or more lands on the card and reads back in the web UI's history.

### T-22 Version stamp for untagged builds

- **Read:** LEDGER D-14, L-166; `scripts/auto_firmware_version.py`; `lib/OTA/src/semver_extensions.cpp`.
- **Why:** the web UI's System page showed empty display and controller versions. The build stamps
  `git describe --tags --dirty --match "v*"`, and this shallow clone has no `v*` tag (L-159).
- **Changed by the owner (2026-12-07):** the card first planned a fork tag `v1.10.0-gaggifree1` and a release
  (RELEASES.md section 2). The owner wants no tags or releases: builds are named by their commit (D-14). The tag had
  been created locally on `4db45c7`, never pushed; it is deleted.
- **Do:** when no `v*` tag describes the commit, stamp the fork's two envs `v0.0.0-g<sha>[-dirty]`, switched on by
  `custom_version_fallback = commit` in their `platformio.ini` sections. The stock envs stay as they were.
- **Done when:** both fork builds print the commit stamp and their images hold it; the stock `controller` still stamps
  an empty version; the module's own version parser takes the new stamp.
- **Result (2026-12-07):** done; see L-166. All three builds pass; the fork images carry `v0.0.0-g539e877-dirty` (built before the commit), the stock `controller` stamps nothing and is the 735,153 B baseline. Not flashed: the boards run T-27's flash of `86e934a`, built while the tag existed, and show `v1.10.0-gaggifree1-7-g86e934a`; the next flash of both boards shows `v0.0.0-g<sha>`.

### T-23 Upstream-merge runbook

- **Result (2026-12-08):** done. [UPSTREAM.md](UPSTREAM.md) is the runbook; where it differs from the steps below (no
  tags, flashing both boards by hand), it is the current one. Upstream had moved, so the same pull request merges `459b16f`
  to `27fe64d` with no conflicts (L-185). Built and host-tested; nothing was flashed.

- **Read:** HANDOVER section 2 (the "Firmware changes" row); STM32-PORT.md sections 3 to 5; `scripts/stm32_sources.py`;
  `ports/stm32/stm32_compat/`; PLAN section 3 rule 5; LEDGER D-14 (no tags; builds named by commit).
- **Why:** the owner wants upstream's releases (about one every two months; `v1.10.0` on 2026-11-18). On 2026-12-07 the
  branch sat on upstream `master` `459b16f`, with nothing new upstream. The fork modifies 23 upstream files (about 450
  added lines, mostly behind build flags); everything else it adds is new files upstream never touches.
- **Do:** write `UPSTREAM.md`, a step-by-step runbook a later session follows on its own:
  1. `git fetch upstream master` (shallow clone: no tags; builds are named by commit, D-14). List the upstream commits and the files they touch,
     and flag those in the 23 files (`git diff --diff-filter=M --name-only master...HEAD`) and in
     `lib/GaggiMateController`, `lib/NanoPbComm` and `src/controller`.
  2. Merge, do not rebase: the branch is public. Merge on a branch cut from `origin/master`. Since T-39 `master` takes
     only pull requests and the repository allows only squash merges, which would drop upstream's history. The runbook
     has to say how that pull request lands as a merge commit (AGENTS.md, Git workflow).
  3. Review for the STM32 port in particular: ESP32-only calls new to controller code (the STM32 build fails, or worse,
     links a stub), new controller source files (`scripts/stm32_sources.py`), new tasks (stack size, task watchdog mark,
     `[diag]` entry), timing changes in `Heater`, `DimmedPump`, `ADSAdc`, `Max31855Thermocouple`, and any change to the
     thermal-runaway or link-loss stops (keep them).
  4. The link protocol version (`proto=` in the logs): if it changed, the two boards only talk after both are flashed.
     Always flash both boards together anyway.
  5. Build `controller-stm32-blackpill`, `display-headless-n16r8` (after `scripts/build_webui.sh`, since the web UI
     changes too) and the stock `controller`; run `python -m platformio test -e native -i test_ota_loadtest`. The stock
     check becomes: the stock `controller` built from the merged tree matches the one built from the upstream commit
     alone, apart from the embedded version, ELF hash and checksum (the method in T-19's result).
     The runbook must name `test_frozen_link` (T-33): if it fails, the merged module may no longer talk to the
     bootloader on the board, so stop before flashing and follow its header (STM32-PORT.md 13.11).
  6. Flash both boards (machine unplugged), then with the controller log running: boot report, `Link up`, heat-up, one
     shot. No tag (D-14): the System page shows `v0.0.0-g<sha>` of the merged commit. Update HANDOVER section 2 with
     the upstream commit merged and the newest upstream release it contains.
  Also a short list of where conflicts are expected and how each was resolved last time, kept current by every merge.
- **Done when:** `UPSTREAM.md` exists and HANDOVER links it. If upstream has moved by then, the session also does the
  merge by the runbook and records it; if not, it walks steps 1 and 5 on the current tree to check that they work.

### T-24 Update the BlackPill through the module (moved)

Moved to the side quest [SQ-02](side-quests/SQ-02-blackpill-update-through-module.md) on 2026-12-07 at the owner's
request: it is an improvement beyond the drop-in swap. Its stages that change firmware get new T-cards when they start
(side-quest rule 4). The number T-24 is not reused.

### T-25 Controller log and console over Wi-Fi (SQ-03 stage 1)

- **Read:** [SQ-03](side-quests/SQ-03-controller-log-over-wifi.md) sections 2 and 3; `gm_log` in
  `ports/stm32/stm32_compat/src/esp_compat.cpp`; `UartTransport`; the pump tasks in `GaggiMateServer.cpp` and
  `GaggiMateClient.cpp`; `WebUIPlugin::setupServer`.
- **Do:** a third J1 channel (`CHANNEL_LOG`) behind `-DGM_REMOTE_LOG`, set in `env:controller-stm32-blackpill` and
  `env:display-headless-n16r8` only. Controller: a 4 KB ring of whole log lines fed by `gm_log`, the diagnostics and the
  post-mortem report, sent by the server's pump task while the module is subscribed, never waiting for room; `CONSOLE`
  characters into the serial command handler. Module: subscribe, keep 32 KB of text, `GET /api/controller/log` and
  `POST /api/controller/console`. Bench: `scripts/bench/remote_log.py`. Host tests for the pure parts.
- **Done when:** all builds pass; host tests pass and catch mutations; stock `controller` 735,153 B / 61,812 B,
  `display` and `display-headless-8m` unchanged; SQ-03, the UART README, STM32-PORT.md, LEDGER and HANDOVER updated.
- **Result (2026-12-07):** done, built, **not run on hardware** (SQ-03 stage 2). Channel 2 on J1 behind `-DGM_REMOTE_LOG`
  in the two envs. Controller: `src/controller/stm32_remote_log.cpp` with the ring in `gm_remote_log_logic.h`; `gm_log`, the
  diagnostics and the post-mortem reporter feed it; the server's pump task sends one frame per 50 ms at most, only when
  USART2's transmit buffer has room; `CONSOLE` characters reach `handleSerialCommand` from the loop task. Module:
  `src/display/core/ControllerLog.cpp` and `LogTextRing.h`, routes in `WebUIPlugin`. The facades gained only
  `uartTransport()`, `uartPort()` and `onPumpPass()`, all behind the flag. Host test `test/test_remote_log`: 22 pass, 15
  mutations each caught; the full native run passes 16 of 17 suites, 212 test cases (`test_ota_loadtest` does not build on
  Windows, as before). Sizes, each against a clean build of `e2871df` with the same version stamp: STM32 158,180 B / 28,852 B
  (+1,112 B / +4,392 B); `display-headless-n16r8` 3,085,661 B / 83,180 B (+3,836 B / +56 B); stock `controller`
  735,185 B / 61,812 B, `display-headless-8m` 3,074,109 B / 82,652 B and `display` 3,984,605 B / 97,016 B, each equal to the
  clean build. Against the recorded
  735,153 B the stock `controller` is 32 B larger only because this tree's version stamp is longer
  (`v1.10.0-gaggifree1-1-ge2871df-dirty`). LEDGER L-161, R-23.
- **Bench (2026-12-07):** flashed on both boards at `86e934a` and run on the owner's machine, off and on mains (SQ-03
  stage 2): boot lines, boot report, `S` over the console, diagnostics, a controller reset and about 10 minutes on mains
  without lost lines or dropped frames. LEDGER L-167.

### T-26 Autofill autotune heater wattage from machine profiles

- **Read:** `web/src/utils/machineProfiles.js`; `web/src/components/MachineProfileControl.jsx`;
  `web/src/pages/Settings/tabs/CalibrationTab.jsx`; `src/display/core/MachineProfiles.cpp`; the
  built-in profiles in `web/src/data/machineProfiles/`.
- **Do:** add optional top-level `heaterWattage` metadata to machine profiles, validate it in both
  the web app and display firmware, retain it in saved profile references and exports, and use it
  to prefill the Calibration tab's autotune wattage. Keep it out of controller settings, preserve
  the 1360 W fallback for profiles without the field, and do not overwrite manual edits unless the
  selected profile changes. Populate only profiles whose wattage is already documented in the UI.
- **Done when:** web tests, lint and the production build pass; the required firmware builds pass;
  a browser check shows a non-default profile wattage in the real input and preserves a subsequent
  manual edit; LEDGER and HANDOVER record the result.
- **Result (2026-12-07):** done. Optional integer `heaterWattage` from 300 to 1500 W is validated
  in both implementations, retained in saved references and exports, and resolved from full profiles,
  saved imported references or the built-in catalog. Both Gaggia Classic profiles are revision 2 with
  1360 W; other profiles keep the existing fallback rather than guessing voltage-dependent values.
  `web/test/heater-wattage.test.js` adds 5 tests; all 33 web tests pass, ESLint has no errors (13
  existing warnings elsewhere), and the production web build succeeds. Browser verification against
  a local mock settings response populated 950 W from a saved reference, then preserved a manual
  change to 1000 W. All required firmware builds pass: `display-headless`, `display-headless-n16r8`,
  `controller` and `controller-stm32-blackpill`. No autotune was started and nothing was flashed.
  LEDGER L-162.
- **Bench (2026-12-07):** on the module at `86e934a`, the 1360 W reached the autotune. The revision bump makes the UI ask
  for a reload that would undo autotuned gains: proposed as T-28. LEDGER L-167.
- **Changed by T-28 (2026-12-09):** the two Gaggia Classic profiles are back at revision 1 without `heaterWattage`
  (1360 W is the default anyway). The field stays supported for other profiles. LEDGER L-191.

### T-27 Keep PID autotune alive under the STM32 task watchdog

- **Read:** LEDGER L-147 and R-16; `Heater::loopAutotune()` and `Heater::loopTask()` in
  `lib/GaggiMateController/src/peripherals/Heater.cpp`; `gm_task_watchdog{,_logic}.h`;
  `test/test_task_watchdog` and `test/test_autotune_simc`.
- **Problem:** the owner started PID Autotune in Calibration; the UI said it was in progress, but the boiler never showed
  full power. `loopAutotune()` contains the whole tune, while T-05 marks the heater task alive only after `loop()` returns.
  The six-sample baseline keeps the heater off for about 6 s, longer than the heater task's 2 s watchdog timeout, so the
  STM32 fail-safe can stop and reset the controller before `Autotune::maxPowerOn` is acted on. This mechanism is DERIVED
  from the code and the owner's symptom until the bench reproduces it.
- **Do:** mark `TASK_HEATER` alive at the start of every approximately 1 s autotune control cycle under
  `GM_PLATFORM_STM32`; do not raise or bypass the watchdog timeout. Add a native regression test that executes the real
  `Heater.cpp` autotune loop with a simulated clock, GPIO and flat temperature sensor. Check that the baseline finishes,
  the output reaches full power, heartbeat gaps stay within 1 s, and the flat plant ends in the normal timeout callback.
- **Done when:** the new test and the existing autotune/watchdog suites pass; `controller-stm32-blackpill`,
  `display-headless-n16r8` and stock `controller` build; STM32-PORT.md, LEDGER, PLAN and HANDOVER are updated. Then flash
  the controller over ST-Link with mains unplugged and run autotune once without mains: after the baseline the heater
  output must turn on and no `task-stall` reset may occur before the expected no-heat timeout. Finally, with the machine
  closed and the PLAN section 3 / phase 6 mains setup, start below 50 C and confirm full power after the baseline, no
  reset, and either saved valid gains or the explicit autotune-failed UI without a watchdog fault.
- **Result (2026-12-07, code and host verification done; bench open):** `Heater::loopAutotune()` now calls
  `gm_task_alive(TASK_HEATER)` at each control-cycle boundary. `test_heater_autotune` passes, along with
  `test_autotune_simc` (5) and `test_task_watchdog` (20): 26 focused cases total. STM32 158,204 B flash / 28,852 B RAM;
  stock `controller` 735,185 B / 61,812 B with build stamp `v1.10.0-gaggifree1-5-g20fc70d-dirty`, matching the T-25
  stock size for the same-length stamp. `display-headless-n16r8` also builds successfully at 3,086,333 B / 83,180 B; that
  image includes the separate uncommitted machine-profile changes, so its size delta is not a T-27 result. The fix is
  committed on `master` after `f2e3de1` and not yet flashed. LEDGER L-163.
- **Bench (2026-12-07), done:** controller flashed at `86e934a` over the ST-Link, mains unplugged. The owner skipped the
  no-mains autotune and went straight to mains with the machine closed. Autotune from 28.8 C: 12 flat cycles, then full
  power (about 1.5 C/s) to 46.4 C, heater mark gap 1 s, no reset; gains Kp 30.06, Ki 0.334, Kd 138.83, Kff 0.735 saved.
  The following heat-up to 93 C overshot by 3.0 C and was still 1.75 C over 3 minutes later; whether these gains beat
  the profile's is not settled. LEDGER L-167.

### T-28 A machine-profile reload must not undo autotuned PID gains

- **Found 2026-12-07 (L-167):** T-26 moved both Gaggia Classic profiles to revision 2, so a module that saved the
  revision 1 reference now shows "Profile has been updated - please reload". The reload (`selectProfile()` →
  `profileToForm()` in `web/src/utils/machineProfiles.js`) writes the profile's `settings`, `pid` included, into the
  settings form, so saving it puts the profile's default gains back over gains that autotune saved. On the owner's
  machine the only real change in revision 2 is the `heaterWattage` metadata, so the prompt asks the owner to give up a
  tune for nothing. DERIVED from the code; the owner has not clicked it.
- **Options:** keep metadata such as `heaterWattage` out of the definition hash, so a metadata-only change prompts no
  reload; or have a reload keep the current `pid` when it differs from the profile's (an autotune result), or ask first.
  Either way, add a web test.
- **Done when:** a saved revision 1 Gaggia Classic reference with tuned gains either shows no reload prompt, or a reload
  keeps the tuned gains; web tests, lint and `npm run build` pass; `scripts/build_webui.sh` and the module are rebuilt.
- **Result (2026-12-09):** done, merged as `579e292` (pull request 31). The owner chose to remove the false prompt and to
  protect against a stale settings page. Both Gaggia Classic profiles are upstream's files again (revision 1, no
  `heaterWattage`), so a saved revision 1 reference shows no prompt; the first option above would not have done it alone,
  because the revision is part of the hash. A settings save sends `pid` only when the user set it, and an open page takes
  an autotune result. 41 web tests pass; checked in the simulator and against a mock settings API. **Not on the module
  yet:** until it runs a build with this, the false prompt is still there. A reload or restore of the profile still writes
  its gains over the tuned ones, before and after. LEDGER L-191.

### T-30 Bootloader and slot builds (SQ-02 stage 1)

- **Read:** [SQ-02](side-quests/SQ-02-blackpill-update-through-module.md) sections 4 and 8; [STM32-PORT.md](STM32-PORT.md)
  section 13 (13.2 to 13.5, 13.7, 13.8, 13.12, 13.13); `src/controller/stm32_postmortem.cpp`; `GaggiuinoV3Outputs.h`.
- **Do:** `env:stm32-bootloader`: outputs off first, the watchdog, the slot header checks, `decide()`, the flag writes and the
  start of a slot, running from RAM, in sector 0. `env:controller-stm32-blackpill-a` and `-b`: the controller linked for each
  slot, with its image info block, `slot.bin` for the ST-Link, and an upload that writes `slot.bin` and erases the other
  slot's first sector. The confirm after 60 s (13.5). The post-mortem takes the reset cause from BKP18R in the slot builds
  (13.8). Host tests for the header, `decide()` and the output pin list. No receiver yet: that is stage 2.
- **Owner at the machine:** ST-Link connected, machine unplugged at the wall, to flash the bootloader and slot A and watch
  the boot.
- **Done when:** all builds pass, with the stock `controller` unchanged; the host tests pass; on the bench the controller
  boots through the bootloader, confirms slot A after a minute with the module, a T-15 test fault is reported with the
  right reset cause, and the outputs are off from the first instructions.
- **Owner's answer to SQ-02 Q4 (2026-12-07):** "continue" after stage 0, taken as accepting the defaults in STM32-PORT.md
  13.14 (3 failed trials, 10 unconfirmed boots, confirm after 60 s, 30 s give-up, 8 s bootloader watchdog, BKP18R
  handover).
- **Result so far (2026-12-07): firmware built and host-tested, not flashed.** Two sessions: the first wrote the pure logic
  on branch `claude/stm-uart-update-af0882` and stopped part-way at the owner's request; the second (worktree
  `stm-uart-update-continue-c47a60`) took it over and did the rest. The card was numbered T-28 on that branch; `master` had
  given T-28 to another card meanwhile, and an uncommitted session (SQ-04, the MCP server) had claimed T-29, so it is T-30.
  - `gm_slots_logic.h` (layout, header, CRC, `decide()`, and `vectorTableFits()`), `gm_boot_outputs.h`,
    `scripts/gm_slot_header.py` and `test/test_slots_logic` (30 tests, all pass; one test fixed: it zeroed a version word
    that was already zero).
  - `env:stm32-bootloader` (`src/stm32_bootloader/`, `scripts/stm32_bootloader_build.py`): 1,844 B of sector 0. The start-up
    code was checked in the disassembly: outputs off within the first 34 instructions, then the watchdog, and no SRAM read
    before the copy.
  - `env:controller-stm32-blackpill-a` and `-b` with `scripts/stm32_slot_image.py` (`slot.bin`, ST-Link upload),
    `src/controller/stm32_slots.cpp` (image info block, confirm), `GaggiMateController::slotConfirmReady()`, and the BKP18R
    reset cause in `stm32_postmortem.cpp`. All of it is behind `GM_STM32_SLOTS`.
  - Builds, sizes and the full native run: LEDGER L-168. What was built and where it differs from the design: STM32-PORT.md
    13.15.
  - Not done: clang-format (not installed on this PC; the code is formatted by hand to `.clang-format`'s 128 columns).
- **Bench (2026-12-07), done, machine off mains** (`Detected ZC frequency: 0Hz`), ST-Link and the module's USB on the PC, J1
  connected; the agent flashed and read the log over Wi-Fi (`remote_log.py`). Commit `4966f5a`, stamp `v0.0.0-g4966f5a`.
  1. Bootloader flashed, `Verified OK`. With no valid slot it waited: BKP17R `BLRN`, BKP18R `0x14000000` and BKP19R its
     complement, PA15, PA8, PA1 and PC13 push-pull outputs and low, SWD pins untouched (read over SWD, core running).
  2. Slot A flashed on trial (`GM_SLOT_TRIAL=1`). Log: `slot A: image v0.0.0-g4966f5a, seq 1, on trial, 1 boots on trial (0
     failed), bootloader v1`, boot report `reset=software,pin csr=0x14000000` (through BKP18R), then
     `slot A confirmed after 60 s`. Header over SWD: `GMS1`, layout 1, seq 1, size 160,164 B, confirmed `CONF`, not rejected,
     one boot word "clean"; slot B's header erased.
  3. Reset over the ST-Link: `... confirmed, 1 boots on trial (0 failed) ...`: started as confirmed, no new boot word.
  4. Test-fault build (`-DGM_STM32_TEST_FAULT=1`, confirmed): HardFault after 20.1 s, then `reset=iwdg,pin csr=0x24000000`
     and `stop=hardfault ... cfsr=0x00008200 hfsr=0x40000000 bfar=0x60000000`; the slot was restarted, the crash not counted.
  5. Normal slot A flashed (confirmed). `outputs_poll.tcl` with `RESET_FIRST 1`: from 2 ms after the reset to 45 s, 2,837
     samples, all four outputs low as outputs (the module had the machine in Standby). The first microseconds are covered by
     the disassembly, not by the poll.

  Left on the board: bootloader v1 and slot A at `4966f5a`, confirmed. Upload the controller with
  `-e controller-stm32-blackpill-a -t upload` from now on; `-e controller-stm32-blackpill` removes the bootloader (the way
  back). Seen on the side: while the bootloader waited with no slot, the module logged `link down` and `link up` every 1 to
  2 s, although nothing was sent on J1. It does not affect stage 1; stage 2 talks over J1, so look at it there.

### T-31 Receiver and module side of the update (SQ-02 stage 2)

- **Read:** [SQ-02](side-quests/SQ-02-blackpill-update-through-module.md) sections 4 and 8; [STM32-PORT.md](STM32-PORT.md)
  section 13 (13.6, 13.9, 13.10, 13.12, 13.15); `src/stm32_bootloader/`; `lib/NanoPbComm/src/uart/`.
- **Do:** the bootloader's receiver with `INFO` and `ACTIVATE` (13.6). In the slot builds, the handler that answers `INFO`
  and hands `BEGIN` and `ACTIVATE` to the bootloader, in place of the refusal. `scripts/build_controller_images.sh`, the
  module's embedded images and its start-up check (13.9, 13.12), behind build flags. Host tests for the receive state
  machine and `INFO`.
- **Not in this card:** flashing and the bench (SQ-02 stage 3, with the owner at the machine).
- **Done when:** all required builds pass, the stock `controller` matches a clean build of the same commit, the host tests
  pass, and the module's image holds both controller builds of the same commit.
- **Result (2026-12-08): done; built and host-tested, nothing flashed.** What was built and where it differs from the design:
  STM32-PORT.md 13.16. Figures: LEDGER L-169.
  - Bootloader v2 (`src/stm32_bootloader/boot_update.cpp`, `boot_hw.h`; pure logic in `gm_boot_link_logic.h`,
    `gm_boot_receiver_logic.h`, `gm_md5.h`, `gm_slots_ota.h`): `INFO`, `ACTIVATE` and upstream's `BEGIN`/`DATA`/`END`/`ABORT`
    over J1, from the crystal, with DMA receive; 8,100 B of sector 0. PA2 driven to the UART's idle level from boot.
  - Slot builds: `UartOtaReceiverStm32.cpp` answers `INFO` and hands `BEGIN` and `ACTIVATE` to the bootloader when
    `GaggiMateController::slotEnterUpdate()` finds the machine idle; `controller-stm32-blackpill` keeps the refusal.
  - Module: `lib/NanoPbComm/src/uart/UartOtaSlots.h`, `src/display/core/ControllerSlots.{h,cpp}`,
    `scripts/build_controller_images.sh`, `scripts/embed_controller_images{,_pre}.py`, `-DGM_CONTROLLER_SLOTS` in
    `display-headless-n16r8`. The module image holds both slot builds of its own stamp, byte for byte (checked by search).
  - Stock `controller` byte-identical to a clean build of `6d90292` (735,153 B / 61,812 B). Two placements make that so:
    `slotEnterUpdate()` is declared last in its class and defined, like `gm_slots_prepare_update()`, at the end of its file,
    because the ELF's SHA-256 in the ESP32 app descriptor covers the debug info and its line numbers.
  - Host tests: `test_uart_ota_slots` (16), `test_boot_link` (9), `test_boot_receiver` (22); full native run 21 of 21 suites
    (without `test_ota_loadtest`), 290 cases, 0 failed. 24 of 24 deliberate mutations caught.
  - The T-30 link flapping: put down to the floating PA2 (DERIVED, STM32-PORT.md 13.16); stage 3 checks it.
  - Not done: clang-format left T-30's hand-formatted lines as they were (only this card's lines were formatted);
    `scripts/release_fork.sh` does not run `build_controller_images.sh` (no releases, D-14; stage 3 settles it).

### T-32 Bench the update through the module (SQ-02 stage 3)

- **Read:** [SQ-02](side-quests/SQ-02-blackpill-update-through-module.md) section 4 (stage 3) and 8.3;
  [STM32-PORT.md](STM32-PORT.md) 13.10 and 13.16; LEDGER L-168 and L-169; [scripts/bench/README.md](scripts/bench/README.md).
- **Owner at the machine:** unplugged at the wall for the whole card; ST-Link wired for flashing and for the SWD poll. Say
  before every step which cable goes where and what to unplug.
- **Do:**
  1. Flash bootloader v2 (`-e stm32-bootloader`) and a stage 2 slot A (`-e controller-stm32-blackpill-a`) over the ST-Link.
     The board's bootloader v1 and slot A at `4966f5a` cannot take an update.
  2. From a later commit, with the web UI rebuilt, run `scripts/build_controller_images.sh`, build the module and flash it
     over USB (J1 unplugged at the module while flashing). Its start-up check should then update the controller over J1.
  3. Stage the cases while `scripts/bench/outputs_poll.tcl` watches the four outputs: module held in reset mid-transfer;
     power cut mid-erase and mid-write; a crashing image is reverted; power cycles during a trial do not revert it; a
     rejected image is not sent again; a module taken back to an older build switches the controller back with no transfer;
     keepalives continue during an erase.
  4. Check that the link flapping seen in T-30 is gone (T-31 expects so, from the code only).
  5. Settle whether `scripts/release_fork.sh` should run `build_controller_images.sh` (left open by T-31).
- **Done when:** the module's start-up update installs; the System page shows the same version for both boards; every case
  of STM32-PORT.md 13.10 that the bench can stage ends as its table says, with the outputs off and the controller on a
  valid image or waiting in the bootloader; the cases that could not be staged are named as not verified; and RELEASES.md,
  STM32-PORT.md and HANDOVER.md describe the new path.
- **Result (2026-12-08): done**, off mains with the owner (LEDGER L-171, STM32-PORT.md 13.17). Bootloader v2 and slot A
  `7c487d7` went on over the ST-Link; the T-30 link flapping is gone. A module from `8edc163` updated the controller at
  start (161,268 B in 9 s, confirmed after 60 s), and the System page's data shows `v0.0.0-g8edc163` for both boards. Every
  case that could be staged ended as 13.10 says, with the outputs off: module reset mid-transfer (resumed), module silent 40 s
  (bootloader gave up after 30 s), SWD reset during each sector erase, owner's power cut with a half-written slot and during
  a trial, 10 unconfirmed boots (rejected), a crash-loop image (rejected at the third crash), D7 (rejected image not resent)
  and D8 (older module switched back with `ACTIVATE`), no valid slot (slot A sent). Not staged, so not verified: power cuts
  during the single-word flag writes, bad images, an update during a trial, a hung bootloader, J1 pulled mid-transfer, a real
  power cut timed into an erase. Commits: `8edc163` bench tools (`slots_read.py`, `reset_during_erase.tcl`, `esp_log.py`
  reset command, `outputs_poll.tcl` duration), `6c5823a` `-DGM_STM32_TEST_FAULT_EVERY_BOOT` (test builds only). Item 5
  settled: a release must embed the images (T-34), not done because there are no releases. J1 stayed connected throughout,
  module flashing included (owner's choice). Left on the machine: slot B `8edc163` running, slot A `7c487d7` as the fallback,
  module `8edc163`.

### T-33 Test that guards the frozen link against upstream merges

- **Why:** the bootloader is written only over the ST-Link, so an upstream merge that changes the J1 format would leave a new
  module unable to talk to it. Upstream changed that format once, on 2026-11-12 (L-170), and only the baud rate was checked
  at build time. Asked for by the owner on 2026-12-08.
- **Do:** a host test that records the bytes of the frozen path (STM32-PORT.md 13.11) and fails when upstream's code no
  longer produces them; a note where upstream merges are described. No firmware change.
- **Done when:** the test passes on the current tree and fails on deliberate changes to upstream's link code.
- **Result (2026-12-08):** done. `test/test_frozen_link` (6 tests) compiles upstream's `UartTransport.cpp` on the host; it
  passes, and 17 of 17 deliberate changes made it fail. Noted in AGENTS.md (Git workflow), STM32-PORT.md 13.11 and T-23,
  whose `UPSTREAM.md` does not exist yet. Test code and docs only, so no firmware env was built.

### T-34 Release script embeds the controller images; nightly pre-releases (SQ-05 stage 1)

- **Why:** since SQ-02 the module's embedded slot builds are the controller's only update path (D10), and a module built
  without them only warns. T-32 settled that a release must carry them (STM32-PORT.md 13.17). Releases came back on
  2026-12-08 (D-17): the module updates over Wi-Fi from the fork's releases, and test builds go out as the rolling `nightly`
  pre-release (SQ-05 section 3.0, L-174).
- **Read:** SQ-05 sections 3.0 and 4; RELEASES.md sections 1, 2 and 4; LEDGER L-174, D-17; `scripts/release_fork.sh`;
  upstream's `.github/workflows/build-nightly.yml` (how it writes `version.txt` and publishes `nightly`).
- **Do:**
  1. In `scripts/release_fork.sh --build`, run `scripts/build_controller_images.sh` before the module; add a check that the
     module image embeds both slot builds stamped with the tag (link map or `controller_images.h`); replace the
     `controller-stm32-blackpill` asset (no bootloader) with the bootloader and slot A images for the ST-Link.
  2. A nightly mode: publish or replace the release `nightly`, marked pre-release, with the module image, the controller
     assets and a `version.txt` holding the build's exact stamp. The script moves no tag and pushes nothing; it prints the
     tag push for the owner, as it does for releases.
  3. On the host, with the module's own `semver_extensions.cpp` and `semver.c` as RELEASES.md section 2 did, check how
     builds after a tag order (`-gaggifree1-3-g<sha>` against `-gaggifree1-12-g<sha>`, a nightly against the next tag), and
     record the result in L-174.
  4. Find out what a pushed `v*` tag and the `nightly` tag start in the fork's Actions now (RELEASES.md section 4 and
     HANDOVER disagree; SQ-06's T-38 adds the fork's own CI), and make sure upstream's `build.yml` and `build-nightly.yml`
     cannot publish under the fork's release names.
  5. Update RELEASES.md for D-17: section 2 is in use again, section 4 gains the nightly mode, and section 1's flashing
     steps name the Wi-Fi update with USB as the fallback once SQ-05 stage 2 has run.
- **Done when:** `--dry-run --build` passes on a tagged test tree and refuses a module built without the images; the nightly
  mode's dry run prints a correct `version.txt` and `gh` command; the ordering check is recorded.
- **Result (2026-12-08):** done, dry runs only; nothing was tagged, pushed or published. `scripts/release_fork.sh` builds the
  slot builds into the module and checks that the module image holds both byte for byte, stamped like the module; it
  publishes the bootloader and slot A for the ST-Link instead of the image without the bootloader; `--nightly` replaces the
  `nightly` pre-release with a `version.txt` after the owner has moved the tag. In a throwaway clone with a local tag,
  `--dry-run --build v1.10.0-gaggifree1` passed, `--dry-run --build --nightly` one commit later printed `version.txt`
  `v1.10.0-gaggifree1-1-g10717b6` and the `gh` commands, and a module built without the images was refused (L-177).
  `scripts/build_controller_images.sh` failed in a fresh tree (PlatformIO wiped slot A before its copy); T-38 fixed it.
  `test/test_ota_version_order` (11 cases) records the ordering in L-174: no nightly before the first release. A pushed
  `v*` or `nightly` tag starts only upstream's read-only `check.yml` and `ota-testbench.yml`; upstream's publishing
  workflows are disabled on the fork (T-38), and the script refuses to run while one is active.

### T-35 Controller update before the startup mode; rejection note counts every crash

- **Why:** two findings of the T-32 bench (STM32-PORT.md 13.17, L-171) that the owner wants fixed (2026-12-08):
  1. The owner's `startupMode` is Brew. `Controller::onSystemInfo()` applies it (`setMode(settings.getStartupMode())`, about
     line 473) the first time the application answers, about half a second before `ControllerSlots` asks `INFO`. The update
     then waits for Standby (D1): the 15 min standby timeout or the button. Owner: "that should not happen. can you squeeze
     the update before any mode is applied?"
  2. After three crashes the module logs `slot B was rejected (reason 1, 2 failed trials)`. The third crash is written as the
     rejected word, not as a boot word, and the note prints the boot-word count.
- **Read:** STM32-PORT.md 13.9, 13.16 and 13.17; `src/display/core/Controller.cpp` (`onSystemInfo()`, `setMode()`,
  `updateControl()`), `src/display/core/ControllerSlots.cpp` (`run()`, `machineIdle()`, `followUp()`),
  `src/display/plugins/AutoWakeupPlugin.cpp`, `lib/NanoPbComm/src/uart/UartOtaSlots.h`, `GaggiMateController::slotEnterUpdate()`.
- **Do:**
  1. Behind `GM_CONTROLLER_SLOTS` only (`Controller.cpp` is upstream's file; keep the stock display builds unchanged): hold
     the startup mode, and the auto-wakeup's switch to Brew, until the module's start-up check has decided. The machine stays
     in Standby meanwhile (heater setpoint 0), which is what D1 and `slotEnterUpdate()` need. Release the hold when the check
     ends: up to date, rejected, no answer to `INFO`, a refusal, or the new build answering after its restart (do not wait for
     the 60 s confirm; the follow-up keeps running). Put a time limit on the hold (for example 60 s) so that a stuck check
     can never keep the machine cold; past it, apply the mode and fall back to today's wait for Standby. A press of Brew by
     the owner during the hold still wins, as today. Check what the module sends to the controller before the mode is
     applied (initial `mode`, setpoints), and that the protocol-mismatch path still works.
  2. In the module's two rejection notes (`run()` and `followUp()`), count the rejecting crash: for reason 1 (crashed) print
     failures + 1, for reason 2 (never confirmed) the boots. A small pure helper in `UartOtaSlots.h` with host tests in
     `test_uart_ota_slots`. No change to the `INFO` layout, the bootloader or the controller.
  3. Host tests for the hold's decision if it can be made pure; the three standard builds, with the stock `display` and
     `display-headless-8m` unchanged.
- **Owner at the machine:** mains unplugged, ST-Link and module USB-C on the PC, J1 connected (as T-32). Only the module is
  flashed; the controller update it carries goes over J1.
- **Done when:** with `startupMode` Brew left as it is, a module from a later commit updates the controller at start with
  no Standby sent and no wait, and the machine enters Brew once the new build answers; an up-to-date start applies Brew
  within about a second; the outputs stay off over SWD until Brew is applied; a crash-loop image (built as in T-32 with
  `-DGM_STM32_TEST_FAULT_EVERY_BOOT`) ends with a note that says 3 failed trials; the docs (STM32-PORT.md 13.9, RELEASES.md
  section 1, HANDOVER) no longer say the update waits for Standby at start.
- **So far (2026-12-08):** built and host-tested (L-173, STM32-PORT.md 13.18): the hold (`StartupModeHold.h`,
  `ControllerSlots::holdMode()` and `loop()`), `failedTrials()`, 13 new host tests, the five builds; the docs are updated.
  Found on the way: T-37.
- **Bench deferred (owner, 2026-12-08):** run the bench above once the module can be updated over Wi-Fi
  ([SQ-05](side-quests/SQ-05-module-update-over-wifi.md)), and flash the module that way instead of over COM3. Since D-17
  that means SQ-05 stage 2: the normal module is the first release, and the crash-loop module goes out as a test build
  (D-19).
- **2026-12-08 (L-179):** the module runs the first release, but the BlackPill had no power without the ST-Link, so nothing
  was sent. The owner left the controller update for the next power-on on mains: that start runs T-35's
  update-before-the-startup-mode on the machine for the first time, with no SWD reads. The SWD check and the crash-loop
  part stay open.
- **2026-12-08 evening, on mains (L-180):** the update ran before Brew as designed: Brew waited, the slot A build went over
  in 10 s, and Brew came once the new build answered (26.5 s after the module's start). Not checked: the outputs over SWD
  and the crash-loop note. The module then restarted three times (T-57). Build the
  modules from the master of that day: the normal one, and one whose controller images were built with
  `PLATFORMIO_BUILD_FLAGS="-DGM_STM32_TEST_FAULT=1 -DGM_STM32_TEST_FAULT_EVERY_BOOT"` (each slot env, then
  `scripts/embed_controller_images.py --dir src/display/controllerimages --write`, then the module with the variable unset).
  The ST-Link stays on the PC to read the outputs over SWD. Since the release (L-180) the module on the machine has T-35.

### T-36 Zero-cross count at a power-on with mains

- **Result (2026-12-08):** done, with no firmware change and no new bench run. At the power-on on mains recorded in L-180
  the count read 99 Hz (dividing down to 49 Hz), and 100 Hz (50 Hz) at the next boot: the count works on mains. A boot
  without mains is the likely cause of the 0 Hz reading, not a proven one. L-172 and R-04 updated.

- **Why:** L-172. At a power-on boot the pump's start-up count logged `Detected ZC frequency: 0Hz`, so PSM kept deciding
  every half-cycle, where Gaggiuino decides every full cycle. The shot in that boot dimmed normally, and that boot may have
  started on bench power without mains. Found while explaining why the pump sounds quieter than with Gaggiuino (2026-12-08).
- **Read:** LEDGER L-172, L-015, L-042, L-122 and R-04; `lib/GaggiMateController/src/peripherals/DimmedPump.cpp`
  (`setup()`); the PSM library under `.pio/libdeps/controller-stm32-blackpill/PSM`; `scripts/bench/remote_log.py`.
- **Owner at the machine:** nothing to connect. ST-Link and the module's USB-C unplugged, J1 connected, machine on mains as
  in daily use. Switch the machine off at its power switch, wait 10 s, switch it on.
- **Do:**
  1. Before the owner switches on, start `python -u scripts/bench/remote_log.py "$TEMP/t36.log"` in the background. It
     keeps reading through the module's restart. Find `Detected ZC frequency`, `dividing down` and `reset=`.
  2. About 100 Hz, with `dividing down to 50Hz`: the count works on mains. That makes a 0 Hz boot without mains the
     likely explanation, but does not prove it: record the reading in L-172 as that and close the card. About 50 Hz:
     record it; no divider is expected.
  3. 0 Hz on mains: a firmware fault. Make it visible first: behind `GM_STM32_DIAG`, count edges in PSM's weak
     `onPSMInterrupt()` hook and add the rate to the 10 s `[diag]` line. Then find and fix the cause in `ports/stm32` or
     behind `GAGGIUINO_V3_STM32`, with the stock envs unchanged.
- **Done when:** a power-on on mains is logged with its zero-cross count, and either the count is right or the cause is
  found and fixed; L-172 and R-04 updated.

### T-37 The follow-up's INFO must not keep a waiting bootloader in update mode (built and sim-tested; bench pending)

- **Why:** found in T-35 (STM32-PORT.md 13.18). The bootloader restarts its 30 s give-up at every request on the OTA channel
  (`poll()` in `src/stm32_bootloader/boot_update.cpp` sets `g_lastRequestMs`), `INFO` included. After a failure that leaves the
  bootloader waiting, for example a refused `ACTIVATE` (`REASON_NO_ACTIVATION_LEFT` once a slot's 8 activation pairs are
  used) or no answer to `BEGIN`, `ControllerSlots::followUp()` keeps asking `INFO` (every second until an application answers,
  every 10 s after) for 5 minutes. The machine stays stopped in the bootloader for about 5.5 minutes instead of 30 s. The
  outputs stay off, so it is not a safety problem.
- **Do:** on the module only, since the bootloader changes only over the ST-Link (13.11): when the follow-up's `INFO` comes
  from the bootloader and no transfer of the module's runs, send `ABORT`, which makes the bootloader leave at once (13.16), or
  stop asking until the bootloader has given up. Make the decision a pure helper with host tests. Check that a module started
  while the bootloader waits with no valid slot still sends (13.17).
- **Done when:** host tests and the three standard builds pass; on the bench, if a refused `ACTIVATE` can be staged, the
  application starts about 30 s after the refusal at most.
- **Result (2026-12-09):** built, host-tested and sim-tested, not on the machine; the bench check of a refused `ACTIVATE`
  in **Done when** is still due, in the owner's batch test (L-197, STM32-PORT.md 13.18). When the
  bootloader answers the follow-up's `INFO` and holds a slot it can start, the module sends `ABORT` once, and the bootloader
  leaves at once; otherwise the follow-up asks nothing for 40 s at a time, longer than the bootloader's give-up
  (`gm_uart_ota::followUpStep()`). The start check is unchanged and still sends to a bootloader with no valid slot. In the
  BlackPill sim the real bootloader left 0.1 s after the `ABORT`, where `INFO` every second had kept it 40 s.
- **For the owner's batch test** (nothing was installed: the owner's rule since 2026-12-09):
  1. After the next install of a build with this, the controller log (`gm.py log`) shows the usual
     `controller update: slot X runs ..., confirmed` and no `ABORT` line: the normal update is unchanged.
  2. Only if the owner wants the failure path on the machine (machine unplugged at the wall; the ST-Link on the PC and the
     module's USB-C, J1 connected): fill the free slot's 8 activation pairs over the ST-Link (no script for it yet), then
     install a module whose plan is `ACTIVATE` for that slot (the build that slot already holds). The log should show `ACTIVATE refused: bad state, reason 6`, then
     `the bootloader still waits: ABORT ...`, and the application answering within about 10 s; the outputs stay off
     meanwhile.

## SQ-06: code at upstream's bar (T-38 to T-54)

The plan, the owner's decisions and the rules every card follows are in
[side-quests/SQ-06-upstream-grade-code.md](side-quests/SQ-06-upstream-grade-code.md), sections 3 and 4. Read them first.
"Decision N" below means row N of its section 3 table. Each card is one PR. From T-39 on, cards land through the gate that
T-39 builds, not through the local ff-only merge.

### T-38 Fork CI and image comparison (SQ-06 stage 0)

- **Model:** Sonnet. **Owner:** none needed; the agent pushes and merges by decisions 2 and 3.
- **Why:** SQ-06 decisions 2 to 5. Replaces T-16.
- **Read:**
  - SQ-06;
  - `.github/workflows/*.yml` and RELEASES.md section 4;
  - `scripts/auto_firmware_version.py`, `scripts/build_webui.sh` and `scripts/build_controller_images.sh`;
  - AGENTS.md (Commands) and HANDOVER section 8;
  - L-173, which explains how images differ when built at another path.
- **Do:**
  1. Push the local `master` to `origin`. It is a fast-forward, and with Actions off nothing runs. Then turn Actions on.
     Right away, disable upstream's `build.yml`, `build-nightly.yml` and `pr-flash.yml` with `gh workflow disable`: they
     need secrets the fork lacks or they publish. Keep `check.yml` and `ota-testbench.yml`. Do not edit upstream's workflow
     files. Mark T-16 done.
  2. Make builds comparable. `auto_firmware_version.py` should honour `SOURCE_DATE_EPOCH` for the build time and a
     fork-only variable (for example `GM_BUILD_VERSION`) for the version, and behave exactly as today when neither is
     set. Add `scripts/ci/compare_images.sh <base-ref> [env...]`: it builds the base and the head at the same path with a
     pinned stamp and compares the images by hash, bootloader included. It has to work in Git Bash and in CI.
  3. Add `.github/workflows/fork-ci.yml`, a file only the fork has. It runs on pull requests and on pushes to `master`, with
     these jobs:
     - `format`: clang-format 20.1.8 over the PR's changed lines, plus a whole-file check of the fork-added C/C++ files.
       Report-only until T-42.
     - `doc-refs`: rejects bare private IDs (`L-NNN`, `T-NN`, `R-NN`, `D-NN`, `Q-NN`, `SQ-NN`) in source files unless the
       line points at `docs/fork/`. Report-only until T-41.
     - `stm32`: builds `controller-stm32-blackpill`, `-a`, `-b` and `stm32-bootloader`, and writes the sizes to the job
       summary.
     - `stock`: compares the stock `controller` with the PR's base. It fails unless the PR has the label
       `stock-binary-changed`; create that label.
     - `module`: the web UI, the controller images, then `display-headless-n16r8`.
     - `native`: `pio test -e native`, all suites, `test_ota_loadtest` included (it runs on Linux).
     - `web`: when `web/` changed, `npm ci`, `lint:check`, `node --test` and `build`.
     - `cppcheck`: `pio check` on the STM32 env over the fork's code. Report-only until T-42.
     - `sonar`: a SonarQube Cloud scan with a compile database (`pio run -t compiledb`). Skipped while `SONAR_TOKEN` is
       missing; T-39 adds it.
     - `ci-gate`: always runs, and fails if any job it depends on failed. Path-filtered jobs report as skipped, never as
       missing, so a docs-only PR passes. T-39 makes this the required check.

     Cache the PlatformIO toolchains and the pip and npm caches.
  4. Turn on CodeQL default setup through the API, for c-cpp, python, javascript-typescript and actions.
  5. Add `.github/pull_request_template.md` with these sections: Card; What changed; Checked (built, host-tested,
     simulator, on the machine); Safety impact; Stock binary.
  6. In `.gitattributes`, add `*.sh text eol=lf`.
- **Done when:**
  - Every job reports on this card's PR and `ci-gate` is green.
  - A throwaway PR with a deliberate build error turns `ci-gate` red. Close it and delete its branch.
  - `compare_images.sh` reports identical images for a comment-only change.
  - CodeQL has a first analysis.
  - The agent merges this PR once it is green (squash).
- **Done (2026-12-08):** [PR 1](https://github.com/pvyleta/gaggimate/pull/1): `ci-gate` green; a throwaway [PR 2](https://github.com/pvyleta/gaggimate/pull/2) with a compile error and a changed log
  string turned it red, and its stock job passed once labelled; `compare_images.sh` found all 9 images identical for a
  comment-only change; CodeQL analysed `master`. Landed by ff-only merge and push instead of a squash on GitHub, so that
  the local and remote `master` do not diverge before T-39 (L-175).

### T-39 Reviewers, merge gate and the new git workflow (SQ-06 stage 0)

- **Model:** Sonnet. **Owner at the PC** (not the machine) for steps O1 to O3; the agent never sees a secret.
- **Depends on:** T-38.
- **Owner steps:**
  - O1. Install the CodeRabbit GitHub App on `pvyleta/gaggimate` only.
  - O2. Sign in at sonarcloud.io with GitHub and import the fork (free for public repos). Choose analysis in CI, which
    turns automatic analysis off; automatic analysis cannot see code behind the STM32 flags. Save the token as the repo
    secret `SONAR_TOKEN`, and tell the agent the organization and project keys.
  - O3. Run `claude setup-token` in a terminal and save its output as the repo secret `CLAUDE_CODE_OAUTH_TOKEN`. Install
    the Claude GitHub App if the action's docs say it is needed.
- **Do:**
  1. Add `.coderabbit.yaml` (decision 14):
     - chill profile, `request_changes_workflow` on, and author approval off, so an agent cannot approve its own PR;
     - drafts are not reviewed;
     - generated paths are excluded (`src/display/ui/**`, the web assets, `web/dist/**`);
     - strict path instructions for the fail-safe, the task watchdog, `Heater.cpp`'s thermal runaway, the link-loss
       stop, `src/stm32_bootloader/**`, the slot code and `UartOtaSlots.h`. They state the safety rules (AGENTS.md hard
       rule 1, SQ-06 section 4) and the comment policy (decision 9).
  2. Add `.github/workflows/claude.yml` with `anthropics/claude-code-action`. It runs only on comments that mention
     `@claude` and come from the repo owner (`author_association == 'OWNER'`), with secret `CLAUDE_CODE_OAUTH_TOKEN`. No
     automatic review.
  3. Make the `sonar` job live, with the keys from O2.
  4. Repo settings: squash merge only, auto-merge allowed, delete the branch on merge.
  5. Add a ruleset on `master`:
     - a PR is required;
     - required checks: `ci-gate`, CodeRabbit, the SonarQube Cloud gate and CodeQL;
     - conversations must be resolved before merging;
     - no force pushes and no deletion;
     - the owner, as admin, may bypass it in an emergency.

     Test SQ-06 Q2: if a CodeRabbit approval counts, also require one approval.
  6. Rewrite the git workflow in AGENTS.md and CLAUDE.md, and steps 4 and 6 of the TASKS protocol:
     - The flow is branch, push, `gh pr create` from the template, `gh pr merge --auto --squash`, then fix or answer
       every review comment.
     - After the merge, if the main checkout is clean: `git -C <main> fetch origin` and
       `git -C <main> merge --ff-only origin/master`.
     - Hard rule 5 becomes: agents push branches and open PRs; nobody pushes `master`; tags and releases still need the
       owner's word.
     - Add the stock-binary rule (decision 5) and the comment policy (decision 9).
     - In the Claude desktop app, after opening a PR, bind it and turn on Auto-fix.

     Make new session worktrees start from an up-to-date `master`, for example with a SessionStart hook in a checked-in
     `.claude/settings.json` that fast-forwards the main checkout when it is clean.
  7. Transition: any commit on the local `master` that is not on `origin/master` goes in through a PR from a branch at
     that commit.
  8. Prove the gate:
     - A docs-only PR merges on its own once it is green and reviewed.
     - A PR with a failing check, or with an unresolved CodeRabbit thread, stays blocked.
     - Open a draft "whole-fork review" PR: `master` against a branch `upstream-base` at the upstream merge base. It is
       never merged. Record the baseline numbers in SQ-06's log: CodeRabbit's from that PR, and SonarQube Cloud's from its
       analysis of `master` (its free plan analyses no pull request into another branch): open issues by type and
       severity, split into the fork's files and upstream's, with lines of code and duplication.
- **Done when:** everything above holds; HANDOVER section 2 says how changes land; LEDGER D-15 says the change is in
  force.
- **Done (2026-12-08):** [PR 3](https://github.com/pvyleta/gaggimate/pull/3) added the reviewers and the new workflow, and
  the ruleset is on (L-183). A CodeRabbit approval counts, so one approval is required. A docs-only
  [PR 4](https://github.com/pvyleta/gaggimate/pull/4) merged by itself once approved; a failing check
  ([PR 5](https://github.com/pvyleta/gaggimate/pull/5)) and an open review thread
  ([PR 6](https://github.com/pvyleta/gaggimate/pull/6)) each kept a pull request blocked with auto-merge on. The baselines
  are in SQ-06's log. The [whole-fork draft](https://github.com/pvyleta/gaggimate/pull/7) stays open, but CodeRabbit could
  not publish one review of the whole fork, so its numbers come from four temporary drafts of its parts. One
  exception: the owner had PR 3 merged past the gate, because CodeRabbit does not approve the pull request that
  introduces its approval settings.

### T-40 Move the fork's docs to docs/fork/ (SQ-06 stage 1)

- **Model:** Sonnet. **Depends on:** T-39.
- **Before starting:** check that no open PR and no running session has unmerged edits to these docs
  (`gh pr list`). If one does, stop and tell the owner.
- **Do:**
  1. `git mv` these to `docs/fork/`: HANDOVER, LEDGER, TASKS, PLAN, STM32-PORT, RELEASES, SHELVED, AT-THE-MACHINE,
     ENVIRONMENT and `side-quests/`.
  2. Fix every link and path to them: about 50 files, found with grep, including `scripts/`, `platformio.ini`, the CI
     patterns and `.coderabbit.yaml`.
  3. AGENTS.md and CLAUDE.md stay at the root and point to the new paths. README.md and CONTRIBUTING.md stay as they are.
- **Done when:** no link to an old path remains (grep, or a small link check added to `doc-refs`), and CI is green. Tell
  the orchestrating session the move has landed, so it can update the Claude memory pointers.

### T-41 Comments that explain why, not history (SQ-06 stage 1)

- **Model:** Sonnet. **Depends on:** T-40.
- **Scope:** every C/C++, Python and shell line and every `platformio.ini` line the fork added or changed
  (`git diff 459b16f`), tests and the bootloader included.
- **Do:**
  - Delete history and diary text; it belongs in the commit messages and the docs.
  - Make each comment explain why in its own words. Keep the IDs that point at detail the reader needs (D-18); drop
    only those that add nothing. Add a `docs/fork/...` path only where the doc holds detail the reader needs.
  - Fix the stale claims: "untested on hardware", "flashed over USB", and the wrong test name in `UartLog.h:5`.
  - Cut file headers to about 8 lines.
  - Change no code.
- **Done when:** `doc-refs` is green (blocking since D-18); `compare_images.sh` shows every STM32 image, the bootloader and the
  stock `controller` identical to the base, or names the cause of each difference (for example `__LINE__`).

### T-42 Formatting and static-analysis warnings (SQ-06 stage 1)

- **Model:** Sonnet. **Depends on:** T-41.
- **Do:**
  - Run clang-format over the fork-added files (whole files) and over the fork's changed lines in upstream's files
    (hard rule 8).
  - Fix the cppcheck findings: the four `uninitMemberVar`, `constParameter` and `shadowFunction`.
  - In the bootloader, fix `danglingLifetime`, and suppress `comparePointers` on the linker symbols with a reason.
  - Make `format` and `cppcheck` blocking for the fork's code.
- **Done when:** both jobs are blocking and green, and the PR lists the sizes.

### T-43 Split the port into compat, runtime and boot libraries (SQ-06 stage 2)

- **Model:** Opus. **Depends on:** T-42.
- **Do:** decision 11.
  - `ports/stm32/compat` gets the shims: `esp_compat`, `esp_timer`, `Preferences`, the FreeRTOS wrapper headers,
    `NoBleServerTransport`, `ExtensionIOXL9555`, the FreeRTOS config and `hal_conf_extra`.
  - `ports/stm32/runtime` gets the fail-safe, the task watchdog, the diagnostics, the post-mortem, the remote log, the
    slots, the USB log and the log backlog, together with the `src/controller/stm32_*.cpp` files that implement them.
  - `ports/stm32/boot` gets the slot, boot-link, boot-receiver, MD5 and boot-output logic, used by the bootloader, the
    controller and the tests.
  - Split header-only files over about 100 lines into .h and .cpp, and make the tests compile the .cpp.
  - Replace every `../../../../lib/...` include with a library dependency or an include path.
  - Update `scripts/stm32_sources.py`, `platformio.ini` and `[env:native]`.
  - Make `GaggiuinoV3Outputs.h` include what it needs itself.
  - Keep the port outside `lib/` (HANDOVER section 8).
- **Done when:** all envs build and the host tests pass; no include climbs out of a library's root; every size change is
  explained.

### T-44 Upstream naming in the fork's code (SQ-06 stage 2)

- **Model:** Opus. **Depends on:** T-43.
- **Do:** decision 7, over `ports/stm32/**`, the fork's own files in `lib/` and `src/display/core/`, and the bootloader.
  - Use classes or namespaces instead of `gm_*` free functions and globals.
  - Use camelCase methods, `_member` fields and UPPER_SNAKE constants, and match upstream's file naming.
  - Keep every name that the core, the linker script, the vector table or assembly refers to: `_exit`, `yield`, `_write`,
    the handler names and `Reset_Handler`. Compare `arm-none-eabi-nm` before and after, so that no handler silently
    falls back to a weak default.
  - Update the docs that name renamed symbols.
- **Done when:** everything builds, the tests pass, and the nm check shows the same strong handlers.

### T-45 Named constants, one task table, local duplicates (SQ-06 stage 2)

- **Model:** Sonnet. **Depends on:** T-44.
- **Do:**
  - Put the task stack sizes and priorities in one table. Values stay identical; list them before and after in the PR.
  - Name the magic numbers: the fault stack sizes and the assembly offset tied to them, `port > 7`, the 40 MHz clock, and
    the wire offsets in the receiver.
  - Remove the duplicates in the controller and the runtime:
    - the task labels;
    - little-endian packing, as one helper (`ota::getU32` where it fits);
    - the flash keys, using the HAL's `FLASH_KEY1` and `FLASH_KEY2`;
    - the reset flags;
    - the backup-domain unlock;
    - the two post-mortem report loops.
  - Move `extern` declarations into headers, and check every `xTaskCreate` result the same way. The bootloader's
    duplicates are T-51's.
- **Done when:** everything builds and the tests pass, with the task table's values unchanged.

### T-46 Replace the shim's hacks (SQ-06 stage 3)

- **Model:** Opus. **Depends on:** T-45.
- **Do:**
  - Remove `class mutex` from `namespace std`. Compare a standard mechanism in the PR, for example a FreeRTOS
    gthreads backend or a project mutex type.
  - Replace the `xTaskCreate` and `Wire1` macros with functions or objects that do not redefine upstream's names, or
    explain why a macro is the only way.
  - Make `portENTER_CRITICAL(mux)` honour its argument, or document why it ignores it.
  - Stop redefining `configMINIMAL_STACK_SIZE` and `Error_Handler`, or justify each.
  - Document each strong override of a core weak symbol (`yield`, `_write`, `_exit`).
  - Derive or check the unused-vector alias list against the device header instead of keeping it by hand.
  - Drop the `-D` symbol renames in `stm32_sources.py` if a cleaner mechanism exists.
  - Task creation, critical sections and fault vectors keep their exact behaviour. Run the nm check as in T-44.
- **Done when:** everything builds, the tests pass, and the PR lists each hack and what replaced it.

### T-47 Stubs that tell the truth (SQ-06 stage 3)

- **Model:** Sonnet. **Depends on:** T-46.
- **Do:**
  - `esp_timer`:
    - reject `ESP_TIMER_ISR` dispatch;
    - free deleted timers;
    - recover from a failed start of the service task;
    - drop `volatile` from values read inside critical sections;
    - make the timer count safe.
  - `Preferences`: report failure where nothing is stored, but read every caller first. If upstream's code treats a
    failure as fatal, document the behaviour instead.
  - `heap_caps_get_largest_free_block`: return the real largest block, or document what it returns.
  - Delete `Update.h` if nothing in the STM32 build includes it.
  - `ADSAdc` runs on `esp_timer`, so its timing must not change. Host-test the timer bookkeeping if it can be made pure.
- **Done when:** everything builds and the tests pass; if the simulator is available, the ADC timing in the `[diag]` line
  is unchanged.

### T-48 Fault injection in its own env; diagnostics out of the watchdog path (SQ-06 stage 3)

- **Model:** Opus. **Depends on:** T-47.
- **Do:** decision 10.
  - Move the fault injection (`GM_STM32_TEST_FAULT`, `_DELAY_MS`, `_EVERY_BOOT`) into one source file. Only a new
    `controller-stm32-blackpill-faulttest` env builds it, plus slot variants if the bench needs them. The daily envs no
    longer accept these flags.
  - Move the diagnostics branch out of `gm_task_alive`, so a mark is only the store. The diagnostics read the marks
    elsewhere.
  - Document `GM_STM32_DIAG` and `GM_REMOTE_LOG` as features that are on by default, without the "for now".
  - The watchdog marks and timeouts stay identical, and `test_task_watchdog` passes unchanged.
- **Done when:** every env builds, the new one included, and `nm` finds the fault symbol in the faulttest image and in no
  daily image.

### T-49 Fewer #ifdefs in upstream's controller and link code (SQ-06 stage 3)

- **Model:** Opus. **Depends on:** T-48. May use the label `stock-binary-changed`.
- **Do:** decision 6.
  - Add one hook header for the watchdog marks. It replaces the five pasted blocks, and every mark stays at exactly the
    same place, the one in `Heater`'s autotune included.
  - Move the ESP32 API differences into the shim: `PwmLight`'s ledc calls and `GaggiMateServer`'s serial setup.
  - Declare `UartOtaReceiver` once.
  - Make `uartTransport()`, `onPumpPass()` and `CHANNEL_LOG` unconditional, after checking that `test_frozen_link` and the
    stock link stay compatible.
  - Move `detectBoard()`'s Gaggiuino branch into its own function, and add an `outputsIdle()` helper for the repeated
    pump and valve test.
  - Drop the layout tricks that only served byte identity.
- **Done when:** everything builds and the tests pass; the PR gives the count of `#if` lines in upstream's files before
  and after, and explains any change to the stock binary.

### T-50 The display side as plugins; one OTA sender (SQ-06 stage 3)

- **Model:** Opus. **Depends on:** T-49 and T-35. If T-37 is open, coordinate: it changes `ControllerSlots::followUp()`.
- **Do:**
  - Turn `ControllerLog` and `ControllerSlots` into `Plugin`s, registered the way upstream registers its own.
  - Fold `ControllerSlots`' transact and send code into `UartOtaSender`: add `INFO`, `ACTIVATE` and retry parameters, and
    drop the copied constants.
  - Fix the robustness findings:
    - report a failed allocation as a failure;
    - make `_linkUp` a `std::atomic<bool>`;
    - retry when `sendOn` fails;
    - serve `/api/controller/log` in chunks, without the 16 KB double buffer;
    - check `strtoull`;
    - never wait `portMAX_DELAY` on the async_tcp task.
  - Split `enum Reason` into scoped enums per status **without changing any value**; the protocol is frozen.
  - Give the heater-wattage limits names.
- **Done when:** everything builds; `test_uart_ota_slots`, `test_startup_mode_hold` and `test_frozen_link` pass; if the
  simulator is available, a run shows the log and the start-up update still work.

### T-51 Bootloader cleanup (SQ-06 stage 3)

- **Model:** Opus. **Depends on:** T-45. May run beside T-46 to T-49, as it touches only `src/stm32_bootloader/` and
  `ports/stm32/boot`.
- **Do:** decision 8.
  - Move the flash unlock, the error flags and the IWDG start into `boot_hw.h`. Keep `boot_start.cpp`'s inline sequence
    before the SRAM copy where it must stay.
  - Use CMSIS `_Pos` names instead of raw shifts.
  - Name things by decision 7.
  - Behaviour stays identical: the same J1 frames, the same slot decisions, the same watchdog timing.
  - `test_boot_link`, `test_boot_receiver`, `test_slots_logic` and `test_frozen_link` pass.
  - Recheck the start of `Reset_Handler`, up to the SRAM copy, as L-168 did.
  - List the size in sector 0.
  - The board keeps its current bootloader until T-54 reflashes it.
- **Done when:** everything builds and the tests pass, and the PR records the `Reset_Handler` check.

### T-52 Build configuration (SQ-06 stage 4)

- **Model:** Sonnet. **Depends on:** T-50 and T-51.
- **Do:**
  - Give each port library's headers one route.
  - Remove the hard-coded `.pio/libdeps` path.
  - Give the slot envs a shared section.
  - Drop flags nothing uses, such as `-DLED_BUILTIN=PB1` if that holds.
  - Keep flag comments short.
  - Make `stm32_sources.py` select by library or package name, not by path substring.
  - Note why the USB VID and PID are ST's.
- **Done when:** every env builds, and the image sizes are unchanged or each change is explained.

### T-53 Scripts and tests (SQ-06 stage 4)

- **Model:** Sonnet. **Depends on:** T-52.
- **Do:**
  - Make the C++ header the single source of the slot header layout, with a parity test in CI against
    `gm_slot_header.py` and `scripts/bench/slots_read.py`.
  - In `gm_slot_header.py`, compute the CRC from a table and make `selftest()` assert.
  - In `embed_controller_images*.py`, drop the duplicated struct text, open files with an explicit encoding, and fail
    clearly on a missing file.
  - Mark MD5, used as a checksum, as such for Sonar.
  - Make the tests reach the port headers through include paths in `[env:native]` instead of `../../`.
- **Done when:** CI runs the parity test and all tests pass.

### T-54 Strict gates, whole-fork review and the bench (SQ-06 stage 5)

- **Model:** Opus. **Owner at the machine.** **Depends on:** T-53.
- **Do:**
  1. Make every CI check blocking. Refresh the whole-fork review PR and record the Claude review's (CodeRabbit's until
     D-21) and SonarQube Cloud's numbers against T-39's baseline in SQ-06's log. Fix what is left, or record it as cards.
  2. Bench, with the machine unplugged at the wall. Connect the ST-Link and the module's USB-C to the PC, and keep J1
     connected.
     - Flash the bootloader over the ST-Link with `-e stm32-bootloader -t upload`, and the controller through the module.
     - Check the boot report.
     - Check a post-mortem after a faulttest image.
     - Check the watchdog mark gaps and stack margins in `[diag]`.
     - Check an update through J1 from slot A to slot B and its confirm after 60 s.
     - Check bootloader v3 (T-58). The `stm32-bootloader` built from `master` since PR 25 is v3; after its flash the
       module's start log names `bootloader v3`.
     - The switch back before an update (T-58, works with v2 as well, in SQ-07 stage 5's scenarios) needs the newest slot still on trial when a module
       carrying another controller build first asks `INFO`. A trial confirms itself once the controller has run 60 s and
       has had a message from the module in the last 5 s, and a module flash over USB takes longer than that, so the bench
       cannot stage it reliably. Leave
       it to the host tests (`test_uart_ota_slots`, `test_boot_receiver`) and to the BlackPill sim's stage 5, which can
       hold a trial; record it as not benched.
     - Check that the outputs are off over SWD at a stop, as T-13 did.
  3. Record what now runs on the board in HANDOVER section 2 and LEDGER. Set SQ-06 to `done`.
- **Done when:** every check passes and is recorded.

### T-55 Refuse an update while a process runs, and go to standby first (proposed)

- **Why:** SQ-05 Q4 and Q6 (2026-12-08). Upstream's update starts from a WebSocket message (`handleOTAStart`,
  `src/display/plugins/WebUIPlugin.cpp:317-332`) whether or not a shot, steam or water runs. It downloads in the main loop,
  and the module then restarts in the middle of the process. `Controller::onOTAUpdate()`, which would put the machine in
  standby first, has no caller (`src/display/core/Controller.cpp:1459-1462`). The owner wants this as an improvement that
  could go to upstream later. Nothing goes upstream unless the owner asks (D-11).
- **Read:** SQ-05 sections 2.1 and 3.3; `WebUIPlugin.cpp` (`handleOTAStart`, the periodic check at `:97-102`);
  `Controller.cpp` (`onOTAUpdate`, `isActive`, `updating`); how the web app's update page shows a failed start (`web/src`).
- **Do:** in `handleOTAStart`, refuse while a process or an autotune runs, with a reason the web UI can show. Otherwise,
  call `onOTAUpdate()` (standby) before the download starts. Make the decision a pure helper with host tests. Put it behind
  a flag in `display-headless-n16r8` only (hard rule 3), written so that a PR to upstream could drop the flag. If the refusal
  needs new text in the web app, record that as a proposed card (side-quest rule 1 keeps web UI changes out of SQ-05).
- **Done when:** the host tests and the three standard builds pass, with the stock envs unchanged. In the simulator or on
  the bench off mains, Update during a running process is refused, and Update when idle goes through standby first.

### T-56 Roll back a module image that does not come up healthy (proposed)

- **Why:** SQ-05 Q5 (2026-12-08). Arduino's start-up marks a new image valid at once (`initArduino()` and the weak
  `verifyRollbackLater()`, `cores/esp32/esp32-hal-misc.c:203-234`). So a release that boots and then crash-loops, or never
  joins Wi-Fi, stays installed until it is reflashed over USB (SQ-05 section 2.2). ESP-IDF can roll back to the previous
  image by itself, and the framework's SDK config turns that on. It is a candidate for upstream too: the hook is global and
  covers upstream's own update. Nothing goes upstream unless the owner asks (D-11).
- **Read:** SQ-05 sections 2.2 and 3.4; ESP-IDF's OTA rollback documentation (app states,
  `esp_ota_mark_app_valid_cancel_rollback()`, `esp_ota_mark_app_invalid_rollback_and_reboot()`);
  `src/display/plugins/NetworkWatchdogPlugin.cpp` (it restarts the module, `:93`) and `WifiStaWatchdogPlugin`;
  `src/display/core/ControllerSlots.cpp` (the controller update over J1 at start).
- **Do:** behind a flag in `display-headless-n16r8`, override `verifyRollbackLater()` to return `true`. When the running
  image is pending verification, mark it valid once a health check passes, and roll back if the check has not passed
  within a time window. Make the decision a pure helper with host tests. Points to settle first:
  1. Any restart inside the window rolls back a good image: a network watchdog restart, or the machine switched off.
     Keep the window short, or hold the watchdog restart off while the image is pending.
  2. The controller update over J1 at start can take minutes. Leave J1 out of the check, or make the window cover it.
  3. Check that the module's bootloader was built with rollback on. If it was not, the override does nothing.
- **Done when:** the host tests and the three standard builds pass, with the stock envs unchanged. On the bench off mains,
  a test build that never passes its check (`release_fork.sh --test`, D-19), rolls back to the previous
  image by itself, and a healthy build stays.
- **Size (estimate, 2026-12-08):** small. About 100 lines in one new file, one line to register it, host tests, and one
  bench sitting. The work is mostly in the three points above, not in the amount of code.

### T-57 Why the module restarted three times after the first on-mains start of the release (proposed)

- **Why:** L-180. At the first power-on on mains with `v1.10.0-gaggifree1` (2026-12-08), the module updated the BlackPill
  and applied Brew, then rebooted about 10 s after each `switching to Brew`, three times, and stayed up from the fourth boot,
  which began as the controller confirmed its trial. No core dump, and no reset reason reaches the PC over Wi-Fi. The
  BlackPill ran on, and each gap (6 to 10 s) stayed under its 20 s link-loss stop, so the safety stops were not involved.
  **Likely again in daily use (L-212, 2026-12-09):** the machine looked dead from the phone until a power cycle, and later
  the module was on its own access point: it had restarted, missed its 10 s window to join the home Wi-Fi, and does not
  try again until the next restart. No reason could be read: the release has no reset-reason line, and the module keeps
  only about 7 minutes of log, in RAM.
- **Read:** LEDGER L-180, L-212, L-171 (T-32's module was `8edc163`, never run on mains);
  `src/display/core/ControllerSlots.cpp` (the start-up check and the T-35 hold), `StartupModeHold.h`,
  `src/display/core/ControllerLog.cpp`; the module's sdkconfig for the core dump (`CONFIG_ESP_COREDUMP_*`) and the
  brownout detector.
- **Do:**
  1. Make the cause visible over Wi-Fi first. **Partly done:** behind `GM_REMOTE_LOG`, the module writes its own reset
     reason (`esp_reset_reason()`) and, after a panic, the core dump's summary to the controller log at start, like the
     BlackPill's `[boot]` line (`ModuleResetReport.h`, `ControllerLog.cpp`;
     [PR 8](https://github.com/pvyleta/gaggimate/pull/8), squash commit `cd20542` on `master`, built and host-tested
     only). It is not in `v1.10.0-gaggifree1`, so the machine
     does not have it yet. Still to do: put it on the machine in a build; check that a panic leaves a core dump that
     `gm.py coredump` can fetch; and close the reader's gap: `remote_log.py` notices a restart only when the log's start
     moves, so a new boot that has already logged past the reader's old offset loses its first lines, this one among them.
     Give the log a boot identity, or read it from the start again after a restart. The line sits in the module's 32 KB
     log in RAM, which holds about 7 minutes and is lost at a power cycle (L-212): after an incident, read it within
     minutes and before switching off, or have `remote_log.py` running.
  2. Reproduce: a controller update with a trial, off mains with the ST-Link powering the BlackPill (L-179), or in the
     simulator (SQ-07). Then on mains if needed, with `remote_log.py` running before the power-on.
  3. Fix the cause, or record why it cannot recur.
- **Done when:** the reset reason of a module restart on the machine has been read on the PC over Wi-Fi, and the restarts
  are explained and either fixed or shown not to recur at a later power-on on mains.

### T-58 Triage the serious findings of the first whole-fork review (done)

- **Why:** T-39's baseline (SQ-06 section 7). CodeRabbit raised these on the fork's code at `cd20542`: every critical
  and major finding that is not caused by the split into parts, 22 in all. None has been checked, and some may be wrong.
  Their full texts are in the reviews of [PR 13](https://github.com/pvyleta/gaggimate/pull/13),
  [14](https://github.com/pvyleta/gaggimate/pull/14), [16](https://github.com/pvyleta/gaggimate/pull/16) and
  [17](https://github.com/pvyleta/gaggimate/pull/17).
- **Update safety (6):**
  - `gm_slots_logic.h`, `freeSlotFor()` (the critical one), and the receiver that uses it: an update while the newest image
    is on trial can erase the last confirmed slot before the new one is safe to boot
    ([comment](https://github.com/pvyleta/gaggimate/pull/16#discussion_r4847179745)), 2 findings;
  - `GaggiMateController::slotConfirmReady()`: a reconnect counts like a ping
    ([comment](https://github.com/pvyleta/gaggimate/pull/17#discussion_r4847172361));
  - `scripts/stm32_slot_image.py`: the upload over the ST-Link can overwrite or erase the confirmed slot, 3 findings.
- **The module (4),** PR 13:
  - `ControllerSlots.cpp`: the startup hold can switch the machine out of Standby during a controller update, and a
    disconnect during a held Brew can leave Brew active without a controller link;
  - `StartupModeHold.h`: a held wake-up is not cancelled when the user selects Standby;
  - the controller console route passes input from any client that reaches the module on to J1.
- **A secret (1),** PR 14: `gm.py set` can print a password in its before-and-after comparison.
- **`gm.py` brew and flush (3),** PR 14: starting while a process runs, cleaning up after an interrupt during the start,
  and a stop that does not stop a timed flush.
- **Logging (1):** `esp_compat.cpp`, `gm_usb_try_write()` can block when an interrupt above the kernel's ceiling calls it
  ([comment](https://github.com/pvyleta/gaggimate/pull/16#discussion_r4847179593)).
- **Release, build, CI and sim (7),** PR 14: four findings in `release_fork.sh` (the reset vector check, keeping the old
  nightly until the new one is ready (moot since T-60), one folder for building and staging, rechecking the remote tag); the status of
  `compare_images.sh` when collecting an image fails; CI jobs that only report; paths not escaped in `sim-stm32/run.sh`.
- **Do:** check each against the code. Fix what is real, safety paths and the password first, under SQ-06 section 4's
  rules; answer the others here.
- **Done when:** every item is fixed or answered.
- **Result (2026-12-08):** done (L-187). 16 findings were real and are fixed, 5 were wrong or had no effect, and 1 is
  fixed in part, its rest gone with T-60 ([PR 21](https://github.com/pvyleta/gaggimate/pull/21)). PRs: [23](https://github.com/pvyleta/gaggimate/pull/23) `gm.py`,
  [25](https://github.com/pvyleta/gaggimate/pull/25) update safety, [26](https://github.com/pvyleta/gaggimate/pull/26)
  the module's start-up hold, [27](https://github.com/pvyleta/gaggimate/pull/27) release, CI and sim scripts,
  [29](https://github.com/pvyleta/gaggimate/pull/29) `flush stop`. Verdicts, one per finding as the card lists them
  above (16 + 5 + 1 = 22):
  - **Update safety.**
    - Real, fixed (PR 25): an update while the newest image ran on trial could erase the last confirmed slot (the critical
      finding and its twin on the receiver). STM32-PORT.md 13.10 had accepted that window. The module now switches back
      to the confirmed build with `ACTIVATE` and sends into the trial's slot (`PlanKind::Revert`); this guards bootloader
      v2 on the board. The guard is in the source only: the module on the machine (`v1.10.0-gaggifree1`) does not carry
      it, so until the next module release is installed, an update while a slot is still on trial can still erase the
      confirmed one. Bootloader v3 also refuses such a `BEGIN` (`REASON_LAST_CONFIRMED`) and then leaves; it reaches the
      board only with T-54's ST-Link flash.
    - Real, fixed (PR 25): `slotConfirmReady()` counted a reconnect like a ping. It now uses `lastModulePingTime`, which
      only a message from the module sets.
    - Wrong, all three `stm32_slot_image.py` findings: the ST-Link upload is the recovery path and replaces both slots on
      purpose. It writes sequence 1 and erases the other slot, so that the image just flashed is the one that starts. An
      upload cut short is repaired by running it again, since it depends on no image on the board. A trial upload
      (`GM_SLOT_TRIAL=1`) is for watching a confirm or a rejection on the bench; a rejected one leaves the bootloader
      waiting for the module. What the module then sends depends on the slot states that bootloader reports, which in the
      boot that wrote the rejection are the ones from before it (T-70); the ST-Link upload without `GM_SLOT_TRIAL`
      recovers in every case. `verify_image` passes unchecked only if OpenOCD cannot allocate the image's 160 KB on the
      PC, and the bootloader checks the image CRC at every boot anyway. Keeping a fallback is the job of
      the update through the module.
  - **The module.**
    - Real, fixed (PR 26): the 60 s limit released a held Brew during an install; the owner's Standby did not cancel a
      held mode; a drop between `poll()` and `setMode()` was lost. One narrow race remains (L-187): if the 60 s limit runs
      out in the instant the install starts, the held mode can still be applied once.
    - Wrong in effect, the console route: it reaches `handleSerialCommand()`, whose one command is `S`, a read-only status
      dump. The module's HTTP API has no authentication by upstream's design, and any client on the LAN can already start
      a brew or install firmware. A console command that changes anything would need a gate first.
  - **`gm.py`.** Real, fixed (PR 23): the password in `set`'s comparison; `brew start` over a running process; Ctrl+C
    during the start. `flush stop` with a timed flush: fixed in [PR 29](https://github.com/pvyleta/gaggimate/pull/29),
    which reports a process that runs on instead of claiming success. PR 23 had it end any utility process, which would
    also end a descale or a backflush.
  - **Logging.** Real as a gap in the contract, fixed (PR 25): no interrupt above the kernel's ceiling calls
    `gm_usb_try_write()`, so nothing could block. The USB and UART interrupts at priority 1 do not log, the fault handlers
    write RTC registers, and EXTI and the timer run at priorities 6 and 14, which the mask holds off. `gm_usb_log.h` now
    states the rule.
  - **Release, build, CI and sim.**
    - Real, fixed (PR 27): the reset vector check; `--build` with `--build-dir`; the tag read again after the prompt;
      `compare_images.sh` ending with status 1 on an operational failure; paths with a space in `sim-stm32/run.sh`
      (refused with a clear message).
    - Real, fixed in part (PR 27): `--nightly --draft` no longer deletes the public nightly. The rest, keeping the old
      nightly until a new one is uploaded, went away with T-60 ([PR 21](https://github.com/pvyleta/gaggimate/pull/21)), which removed the nightly mode (D-19).
      Serialising publishers is not needed: the owner is the only one, and upstream's publishing workflows are off.
    - Wrong, CI jobs that only report: `format` and `cppcheck` report only until T-42 clears their baselines, and T-54
      makes every check blocking. That is SQ-06's plan, not an oversight. `doc-refs`, which the review also named, has
      blocked `ci-gate` since D-18: an undefined ID fails it.

### T-59 Keep the PC's ccache hook in the repo, with a set-up script

- **Why:** found 2026-12-08 while writing ENVIRONMENT.md. The compiler cache that cuts a module rebuild from about 4
  minutes to under 1 (ENVIRONMENT.md section 2.7) depends on `%USERPROFILE%\bin\pio_ccache.py`, which exists only on
  the owner's PC. A new PC cannot set it up from the repo.
- **Do:** copy the hook into the repo (for example `scripts/dev/pio_ccache.py`, header comment kept), and add a script
  that sets the two user environment variables and writes `ccache.conf` with `base_dir` set to the checkout's parent
  folder. It must do nothing when `ccache` is missing, and change no build output: the stock `controller` image stays
  identical. Point ENVIRONMENT.md section 2.7 at it. Ask the owner before switching the PC from the `~/bin` copy.
- **Done when:** a fresh worktree on the PC gets cache hits through the repo's hook, and the images are byte for byte
  the same with and without it.
- **Done (2026-12-09; the PC itself not switched, see Blocked):** the hook is `scripts/dev/pio_ccache.py` and the set-up
  script is `scripts/dev/setup_ccache.ps1` (`-DryRun`, `-NoEnv`, `-CcacheDir`, `-BaseDir`; tests in
  `scripts/dev/test_setup_ccache.py`). In this fresh worktree, through the repo's hook and a throw-away `CCACHE_DIR`, a
  clean rebuild hit 314 of 314 calls for `controller-stm32-blackpill` and 294 of 294 for the stock `controller`, and the
  images were byte for byte the same with and without the hook. ENVIRONMENT.md section 2.7 has the figures and the
  design: the script puts a copy of the hook in the cache folder (a pointer into a checkout would break every PlatformIO
  run once that checkout lacked the file), and `base_dir` is the main checkout's folder, as on the PC today, not its
  parent: the worktrees are inside it, and a wider folder would rewrite more paths than the project's.
- **Blocked:** the owner's PC still runs the `~\bin` copy of the hook. Switching it changes the owner's user environment
  variable, so it waits for the owner. Once this is merged, in the main checkout (the command is in ENVIRONMENT.md
  section 2.7): run the script with `-DryRun` first. It should say it would copy the hook to `~\.ccache`, update the
  hook's path in `~\.ccache\ccache.conf` and change `PLATFORMIO_EXTRA_SCRIPTS` from `~/bin/pio_ccache.py` to
  `~/.ccache/pio_ccache.py`, and nothing else. Then run it without `-DryRun`, restart the Claude app, VS Code and open
  terminals, and delete `~\bin\pio_ccache.py`. Until then the PC works as before.

### T-60 Test builds as pre-releases, installed by agents over Wi-Fi; no nightly

- **Why:** the owner, 2026-12-08 (D-19): drop the fork's nightly, publish test builds named after upstream's version and the
  commit, as pre-releases if possible, and have agents install them without the owner pressing anything.
- **Done (2026-12-08, L-184; built, host- and sim-tested, nothing published or installed):** `GM_OTA_INSTALL_TAG` in the module,
  `release_fork.sh --test`, `gm.py update`, the nightly mode removed, AGENTS.md hard rule 5, PLAN section 3 rule 4 and
  RELEASES.md. Numbers T-58, T-59, L-183 and D-18 were taken by other pull requests.
  After an install `gm.py update` waits past the new controller's 60 s trial window, so that a following install is
  unlikely to meet a trial slot (the first finding under T-58, unchecked). This is no guarantee: it does not read whether
  the slot confirmed, and a retry that finds the tag already running returns at once.
- **Left (needs the owner's yes for the one release):**
  1. Publish `v1.10.0-gaggifree2` from `master` with this merged, and install it with `gm.py update --latest` (the module's
     firmware cannot install by tag before that).
  2. Publish a test build with `release_fork.sh --test --build` and install it with `gm.py update <tag>`; then go back with
     `gm.py update v1.10.0-gaggifree2`.
- **Done when:** both installs and the way back have run on the machine, and a LEDGER entry records the stamps, the times
  and the mode before and after.

### T-61 Turn silent memory and arithmetic errors into faults: MPU guards, division trap, own fault vectors

- **Why:** asked by the owner on 2026-12-08: what more could make sure everything turns off after a software bug. Every fault
  the Cortex-M raises already ends in the fail-safe stop (T-04, T-05, T-15), but a null-pointer read (address 0 mirrors flash),
  an integer division by zero (returns 0), a stack overflow between task switches and a call into RAM raise nothing, and the
  controller ran on with bad data. The owner approved the list on 2026-12-08; a repeated-crash latch and a "temperature not
  rising" check were discussed separately and are not part of this card.
- **Read:** STM32-PORT.md sections 6, 10, 11 and 14; `src/controller/stm32_failsafe.cpp`, `stm32_postmortem.cpp`; T-48 (fault
  injection gets its own env later; this card only adds kinds to the existing `GM_STM32_TEST_FAULT`).
- **Do:** `CCR.DIV_0_TRP` (not `UNALIGN_TRP`); an MPU no-access region over address 0, with `VTOR` checked and set; SRAM
  execute-never; stack guards (the main stack's bottom, and the running task's, moved at every switch), with the lockup cases
  worked out; MemManage, BusFault and UsageFault on their own vectors. Fork files only, from early in `setup()`; stock
  `controller` identical. Host tests for the pure parts, test faults for each trap, Renode tests if Renode models them.
- **Done when:** built, host-tested and sim-tested; the stock `controller` identical; the bench steps below written for the owner.
- **Result (2026-12-08):** built, host-tested and sim-tested, **not run on the machine** (L-186, STM32-PORT.md section 14).
  `gm_fault_traps_enable()` (`src/controller/stm32_fault_traps.cpp`, called right after `gm_postmortem_boot()`) sets `VTOR` to
  the linked vector table, enables the three fault vectors at priority 0, sets `DIV_0_TRP`, and programs the MPU with
  `PRIVDEFENA` set and `HFNMIENA` clear: region 0 SRAM 0x20000000 to 0x3FFFFFFF execute-never, region 1 0x00000000 to 0x07FFFFFF no
  access, region 2 the main stack's lowest 32 B, region 3 a 32 B guard near the bottom of the running task's stack, moved by
  `traceTASK_SWITCHED_IN()`. The 64-bit division's `__aeabi_ldiv0` divides by zero in hardware, so it traps too. The stop turns the
  MPU off right after the outputs, skips a frame the exception could not push (MSTKERR, STKERR) and records `guard=<stack>`.
  The diagnostics count stack margins from above the guards. Test faults `=3` to `=8` (null read, 32-bit division, task stack
  overflow, call into RAM, main stack overflow, 64-bit division); `=1` now records `busfault`.
  - Checked: `VTOR` is 0x08000000 in `controller-stm32-blackpill` too (the core's `SystemInit()` writes it unconditionally);
    vector fetches bypass the MPU (ARMv7-M ARM B3-37); no code in RAM; the hand-over to the bootloader is a reset; the heap's
    limit after the scheduler starts is the main guard's base.
  - Host: 26 of 26 suites without `test_ota_loadtest`, 342 cases, 0 failed; `test_fault_traps_logic` 12 new cases, 3 new in
    `test_postmortem_logic`; 6 deliberate mutations all caught.
  - Sim (`bash scripts/sim.sh stm32 test`): the 6 existing suites (19 tests) pass with the traps on; `fault_traps.robot` (7
    tests) passes: a normal image runs 60 s with no handler hit, and faults 3 to 8 each stop through MemManage or UsageFault,
    reset 2 s later by the watchdog, and leave the record STM32-PORT.md section 11 expects (`guard=loop`, `guard=msp`). Fault 1 is
    left to the bench: Renode reads unmapped memory as 0.
  - Builds: `controller-stm32-blackpill` 159,060 B / 28,868 B (+856 B / +16 B), `-a` and `-b` 161,628 B / 29,068 B (images 162,148 B),
    stock `controller` 735,185 B / 61,812 B (built; CI compares it with the base). `display-headless-n16r8` has no change of its own
    and was not rebuilt here (this worktree's controller images were stale); CI builds it.
- **Bench steps left for the owner** (agent at the PC, owner at the machine; nothing is flashed until the owner asks):
  0. **Set-up.** Machine **unplugged at the wall** for the whole card (AGENTS.md hard rule 1, PLAN.md section 3). Connect: the
     ST-Link to the BlackPill's SWD pins as wired, its USB to the PC (it powers the BlackPill, L-179); the module's USB-C to the PC
     or a USB charger, so it has power and Wi-Fi; J1 stays connected. Start the module first and leave it running for the whole
     card: at each of its starts it puts the controller build it carries back on the BlackPill (SQ-02).
  1. **Normal build, no false trap.** Flash this card's normal slot A over the ST-Link
     (`python -m platformio run -e controller-stm32-blackpill-a -t upload`). Let it run 10 minutes with the module linked:
     `python scripts/bench/gm.py log` shows `stop=none`, no restart, the `[diag]` lines every 10 s with `msp` and every `stk` above
     256 B. Then press the buttons the web UI offers in Standby only (no brew, no steam: no water or mains).
  2. **Each trap once.** For N in 3, 4, 5, 6, 7, 8 (and 1 for the bus fault): build and flash
     `$env:PLATFORMIO_BUILD_FLAGS = "-DGM_STM32_TEST_FAULT=N"` the same way; 20 s after boot the controller stops, the watchdog
     resets it, and `gm.py log` shows the `[boot]` report. Compare it with the table in STM32-PORT.md section 11 (`stop=`, `ipsr`,
     `cfsr`, `mmfar`, `guard=`). With `scripts/bench/outputs_poll.tcl` running, the four outputs read off across the stop.
  3. **Back to normal.** `Remove-Item Env:PLATFORMIO_BUILD_FLAGS`, flash the normal build again, check `gm_test_fault_poll` is
     absent from its ELF (`arm-none-eabi-nm`), and `gm.py log` shows `stop=none` after one restart. Or restart the module, which
     puts its own release back on the BlackPill.
  4. **Under load, later.** The first brew and steam with this build, on mains with the PLAN section 3 set-up, with
     `remote_log.py` running: no stop, and the `stk` maxima after those paths (T-14 sizes the stacks from them).

### T-62 Build the display simulator from a copy of the sources inside WSL

- **Why:** `scripts/sim.sh` compiles the sources straight from the Windows disk (`/mnt/c`), which WSL reads slowly and
  warns about in a Windows notification ("Performance Tip"). Measured 2026-12-08 on the busy PC: reading the 387 C and
  C++ files under `src/`, `lib/` and `sim/` took 21 s from `/mnt/c` and under 0.1 s from a copy on the Linux disk. How
  much of a whole build that is has not been measured: one full build in a new worktree took 122 s from `/mnt/c`.
- **Do:** time a build both ways on an idle PC. If the gain is worth it, have `sim.sh` bring a copy under
  `~/.cache/gm-sim/<checkout>/` up to date before each build (`rsync`), keeping `sim_data/` in the checkout and `status`
  and `stop` working. Do not move the repository: the Windows builds and flashing need it where it is.
- **Done when:** the timings are written down, and either the faster build is in or the card says why not.
- **Result (2026-12-08):** done, sim-tested (L-192). `sim.sh` keeps a copy of the checkout in
  `~/.cache/gm-sim/<checkout>/tree/` and brings it up to date with `rsync --delete` before every display-sim build;
  `sim_data/`, `status`, `stop`, `wait` and `shot` work as before, since the simulator still runs in the checkout. A
  build with no change took 4.9 s instead of 8.4 s, one changed file 5.7 s instead of 9.7 s, and a clean build 23-29 s
  instead of 27-35 s (medians, copying included). The PC was never idle that evening (load 2 to 14 on 16 threads), so
  the runs alternated between the two ways. Compiler messages name the checkout's files, not the copy's.

### T-63 `sim.sh shot` says it saved a file it did not write (proposed)

- **Why:** found in T-62. `bash scripts/sim.sh shot /c/Users/.../x.png` from Git Bash printed "screenshot saved" after
  Python failed with `FileNotFoundError`: WSL has no `/c/...` path, and the `&&` list that converts the image does not
  stop the script under `set -e`. A relative path (`sim_data/x.png`) works.
- **Do:** fail when the conversion fails, and turn a Git Bash or Windows path into a WSL one (`wslpath`) before the
  hand-over to WSL, or say in the usage that the path is relative to the checkout.
- **Done when:** a bad path makes `shot` exit non-zero with a clear message, and an absolute Git Bash path works or is
  refused up front.

### T-64 BlackPill sim: see every Renode that runs, and Renode's own errors (proposed)

- **Why:** found 2026-12-08 in SQ-07 stage 4c (L-193). `scripts/sim.sh stm32 status` matches only the Renode that
  `stm32 run` starts, so a `stm32 test` run (Renode under `renode-test`) or a Renode started by hand from another session
  is not listed, and "one sim at a time" cannot be checked. And a C# model that does not compile, or any other error in
  a Renode script, makes Renode wait without a word until the time limit: the error never reaches `renode-console.txt`
  or the Robot output.
- **Do:** make `stm32 status` (and the check in `stm32 run` and `stm32 test`) list every Renode process in WSL, with the
  checkout or script it runs. Make a failed model compile or script error visible: for example, `run.sh` compiles the
  models once through Renode's compiler from a Python file and prints its errors before it starts the machine.
- **Done when:** a running `stm32 test` shows in `stm32 status`, and a model with a syntax error fails `stm32 run` and
  `stm32 test` at once with the compiler's message.

### T-65 The controller reports its heater at the last PID output after a stop (proposed)

- **Why:** found 2026-12-08 in SQ-07 stage 4c (L-193). After the link-loss stop the plant saw the heater pin go low,
  but the controller kept reporting `heater 100 %` to the module in every sensor message. `Heater::getDutyCycle()`
  returns the last PID output, and `Heater::stop()` and the `setpoint <= 0` branch of `Heater::loop()` switch the pin
  off without resetting it. The module, its web UI and the shot history then show a heater that is off as fully on.
  Upstream code (`lib/GaggiMateController/src/peripherals/Heater.cpp`, `Heater.h`).
- **Do:** report 0 while the heater is not autotuning and either is stopped or has no setpoint (for example, reset
  `output` when the loop takes the off branch); keep reporting the autotune output while `autotuning` is set, which runs
  with any setpoint. Put it behind the fork's flags or offer it upstream, per hard rule 3. Add a host test, and check it in the sim:
  `plant.robot`'s link-loss test can then require the module to see `heater 0 %` after the stop.
- **Done when:** the module sees 0 % within a report after the stop, the stock `controller` binary is unchanged or the
  change is labelled, and the sim test checks it.

### T-66 A new worktree's second firmware build on Windows compiles everything again

- **Why:** found 2026-12-09 while fixing the same thing for the display simulator (LEDGER L-189). PlatformIO deletes
  an env's build folder when the names of the source files under `src/`, `include/` and `lib/` change. In a new
  checkout the `pre:` scripts create `src/version.h` and `src/display/webassets/machine_profile_schema.h` during the
  first build, so the second build of each env very likely starts from scratch. `scripts/sim.sh` now creates both
  files before it builds; the Windows builds of the firmware envs still do not.
- **Do:** first measure it: two builds of `display-headless-n16r8` in a new worktree, counting `Compiling` lines. If
  the second starts over, fix it without changing any image, for example by creating both files before the build
  (a helper the agents and CI run, or a step in `scripts/sync_master.sh` for new worktrees). The stock `controller`
  image stays identical (hard rule 3), and the stock envs build as before.
- **Done when:** a new worktree's second build of each fork env compiles only what changed, and the images are byte
  for byte the same as without the fix.
- **Result (2026-12-09):** done, built on the PC (L-211); not run on the machine, as nothing in the firmware changed. The
  second build did start over: `display-headless-n16r8` compiled 366 files, then 366 again, then 0;
  `controller-stm32-blackpill` 314, 314, 0; the stock `controller` 294, 294. `python scripts/prepare_checkout.py`
  (new) creates the generated files first, missing ones only, in about a second, and `scripts/sync_master.sh` runs it
  in a session worktree (so does `scripts/build_controller_images.sh`; elsewhere by hand, AGENTS.md Commands). Then the
  counts are 366 then 0, 314 then 0, 294 then 0, also with the three envs built in turn in one tree. `firmware.bin` and
  `firmware.elf` of all three have the same SHA-256 as without it. Its host test: `python -m unittest discover -s
  scripts -p "test_prepare_checkout.py"`. The hook change reaches new sessions once the main checkout has this commit.

### T-68 `gm.py update` must not turn Brew back on after someone chose Standby

- **Found 2026-12-09** by the read-only review of the fork against upstream (finding 4, from reading code). `gm.py update`
  remembered the mode before the install (say Brew), set Standby, and at the end restored that mode whenever the machine
  was in Standby with no process: which is also true after a person's own Standby, so the heater came back on though the
  last thing anyone asked for was Standby. While it waited it also sent Standby again whenever it saw another mode with
  no process, so a person who selected Brew during the update was overruled until it finished.
- **Design:** the Standby is `update`'s only while it has seen every mode change and each one was its own. The module
  sends the mode in every `evt:status`, so `Machine` now passes each status to a `watch` function (`StandbyHold` in
  `scripts/bench/gm.py`), and the waits listen on one connection instead of sleeping between reconnects. Turning the
  heater off is never harmful, turning it on is: so the hold may undo, and only restores, on evidence.
  - One change is expected and undone: the startup mode the module applies once after its restart (the owner's is Brew,
    read from `/api/settings` before anything changes; only that key is kept). `update` waits one status interval for a
    person's Standby on its way, then sends Standby.
  - Any other change ends the hold for good: Brew, Steam, Water or Grind chosen, a Standby that `update` did not send
    (including one right after the startup mode), a second startup switch after another restart, an auto-wakeup. No
    more Standby is sent, nothing is restored, stderr says why. A change seen before the install request means "taken
    over: not updating"; one seen during a failed install means no restore either.
  - After the restart, Brew is restored only if the startup mode was seen and undone. If it never came, something held
    it back: a person's Standby drops the module's held startup mode (`StartupModeHold.h`), so nothing is restored.
  - Steam, water and grind still come back as Brew, as before; a process is still never interrupted.
- **Not covered, found while designing:** the module's status carries the mode and nothing about who set it, so a
  Standby chosen while the machine already shows Standby (the web UI's button, HomeKit, MQTT) changes nothing any client
  can see. `update` cannot tell it from silence and restores Brew after it. That is the one way left to turn the heater
  on after a person's Standby. Closing it takes a module change, for example a counter of mode requests in `evt:status`
  behind a build flag, which `update` compares before it restores. Not done: it is outside this card's scope (gm.py
  only), and since 2026-12-09 nothing is installed on the machine until the owner batch-tests. The cheaper alternative
  is that `update` never restores Brew and leaves the machine in Standby, and the owner presses Brew. Recommendation:
  decide after the first on-machine update (T-60), when it is clear how often the gap matters.
- **Ambiguity left in:** with the startup mode Brew, a Brew that a person chooses right at the restart, before the
  module's own switch, looks like the module's and is undone once; their second Brew is respected. Undoing is always
  the safe direction.
- **Also:** a second module restart in the settle window (L-180 saw three on the first start) is the module's own
  startup switch again; it is now taken as someone's change, so `update` leaves the machine as the module put it (Brew,
  until the standby timeout) instead of forcing Standby again, and says why.
- **Done when:** host tests with a fake module cover an untouched machine (Brew restored, with the startup mode Brew and
  Standby), a person's Standby (held back startup mode, beating `update` to it, still on its way, chosen later), a person's
  Brew or Steam (not overruled), a change between two looks, a failed install and a change before the install request;
  the tests fail on the old code. `python -m unittest discover -s scripts/bench -p "test_*.py"` passes.
- **Result (2026-12-09):** done, 62 host tests pass (9 are new; 8 of them fail on the old `gm.py`, and three mutations of
  the new code, sleeping instead of listening, ignoring a startup mode that never came and not waiting for a Standby on
  its way, each fail one). Not run against the machine. No module change, so a Standby chosen while Standby shows stays
  invisible (above).

### T-69 A latching brew or steam switch left on is no new press when the controller link comes up

- **Why:** finding 2 of the read-only review of 2026-12-09, found by reading the code (R-24, L-194). The controller's
  `DigitalInput` reports its first read after each start as a change, and the module took it for a press. After a
  controller restart (task watchdog, a fault, a brown-out, the module updating it, a link loss), a brew rocker left on woke
  the machine from Standby into Brew, and a steam rocker into Steam at about 150 C, with nobody at the machine. With startup
  mode Brew and the brew rocker on at power-on, the same report may start a whole shot (suspected). The owner's Gaggia has
  latching rockers, and `momentaryButtons` is off.
- **Read:** the review's section 2 (held by the session that ran it, not in the repo); `src/display/core/ButtonHandler.cpp`,
  `Controller.cpp` (`onConnectionChanged`, `onButtonState`, `handleBrewButton`, `handleSteamButton`);
  `lib/GaggiMateController/src/peripherals/DigitalInput.cpp`.
- **Do:** on the module, behind a `GM_*` flag set only in `display-headless-n16r8` (and the simulator): after the link comes
  up, a latching switch reported on is its state, not a press, and acts only once it has been off and on again. Momentary
  buttons stay as they are. The decision as a pure helper with host tests; a simulator test if its mock controller can send
  switch reports. Upstream's controller code and the stock images stay unchanged.
- **Done when:** host tests and the three standard builds pass, the simulator test is done or its gap said, and the bench
  steps below are written for the owner's batch test.
- **Result (2026-12-09):** built, host-tested and sim-tested, **not run on the machine** (L-194, R-24).
  - **Where:** on the module, behind `-DGM_SWITCH_RESYNC` in `display-headless-n16r8` and `display-sim` only. The module
    knows when the link comes up, and a fix there leaves upstream's controller code and the stock images alone. Every line
    sits inside `#ifdef GM_SWITCH_RESYNC`, so an upstream pull request would only drop those lines and the flag.
  - **How:** `Controller::onConnectionChanged(true)` calls `ButtonHandler::onLinkUp()`. For each latching switch, the first
    report within 5 s (`SwitchResync::WINDOW_MS`) of a link-up is the state the controller found at its start, not a flip
    (`src/display/core/SwitchResync.h`, pure). On is `FOUND_ON`: `ButtonHandler` counts the switch as pressed with no press,
    so that turning it off is an ordinary release, and `Controller` only logs it and, for a steam switch, sets the "switch"
    warning. Further reports of on are ignored until one of off; then the next on is a press. A later link-up with no report
    of the switch inside the window frees it too: the controller did not restart, so its next on follows a flip to off whose
    report the link loss dropped. A switch that still belongs to a brew + steam combo held through the restart stays the
    combo's: nothing acts, and its release ends the combo as before. Momentary buttons are as they were. The controller's
    report lands 1 to 2 s after link-up (L-157), so 5 s leaves room.
  - **What it costs** (decided here, the owner was asleep): when the link comes back with no controller restart (the
    module's own restart, a short loss), the controller sends nothing, and an owner's flip inside those 5 s is taken for the
    initial state: flipping off and on again starts it. The other choice, a controller that re-sends its switch states at
    every link-up, would need no time window but changes upstream's controller and the protocol's meaning; not done.
  - **Host:** `test_switch_resync`, 23 cases (the decision, and `ButtonHandler` with the flag), 10 deliberate mutations all
    caught; `test_button_handler` unchanged and passing without the flag. Full native run without `test_ota_loadtest`: 28 of
    28 suites, 380 cases, 0 failed.
  - **Reviews:** the local review and CodeRabbit's first round each found a gap with a brew + steam combo held through a
    controller restart (a "switch" warning that stayed on); the final rule is the one above, with two cases. CodeRabbit's
    first round also gave the freeing after a link-up with no report and `/sim/switch` answering 500 when it cannot
    save the rockers; its second, that the simulator's keys 1 and 2 now go through the mock's switch reports, so a key
    reaches the module once, and only while the link is up.
  - **Simulator:** the mock controller had no way to send switch reports without a window, so `sim/` gained
    `POST /sim/switch?index=0|1&on=0|1` and `POST /sim/controller/restart?down=ms`; the mock reports both rockers 1.2 s
    after each link-up, as the controller does, and keeps them in `sim_data/switches` across simulator starts. Driven
    with `gm.py`'s status. With the flag: a steam rocker left on through a controller restart left the machine in Standby
    with the "switch" warning, off then on gave Steam, off gave Brew; the brew rocker the same with Brew; a start with
    startup mode Brew and the brew rocker on gave Brew and no process. The same build without the flag showed the finding:
    Steam and Brew after the restart, and a brew running 5 s after the start (sequence B of the review, so it can happen
    whenever the report lands after the link). The simulator does not cover the J1 link's own timing or a real controller.
  - **Builds:** `display-headless-n16r8` 3,095,177 B / 84,756 B (without controller images, so not comparable with the
    figures in HANDOVER section 2), `controller-stm32-blackpill` 159,060 B / 28,868 B and stock `controller` 735,185 B /
    61,812 B, both the same as at T-61. All SUCCESS. The flag is in neither controller env.
- **Bench steps for the owner's batch test** (agent at the PC, owner at the machine; nothing is installed until the owner
  says so):
  0. **Set-up.** Both boards on a build with T-69 (a module update brings the controller along). Machine **unplugged at the
     wall** for steps 1 to 3. Connect: the ST-Link's USB to the PC (it powers the BlackPill off mains, L-179), the module's
     USB-C to the PC or a charger, J1 as always. Both rockers off. On the PC, `python scripts/bench/gm.py watch` runs the
     whole time (mode, process and warnings once a second).
  1. **Steam rocker through a controller restart.** In Standby, flip the steam rocker on: `steam` (a real flip still works).
     Put the machine in Standby from the web UI and leave the rocker on. Restart the controller: the owner unplugs the
     ST-Link's USB for 3 s and plugs it back (or the agent resets it over the ST-Link). Expect `standby` while the link is
     down and still `standby` 10 s after it is back, with `warn=switch`; before T-69 it went to `steam`. Then rocker off
     (`standby`, the warning goes), on (`steam`), off (`brew`), and Standby again.
  2. **Brew rocker through a controller restart.** The same with the brew rocker: on from Standby gives `brew`; Standby
     from the web UI, rocker left on, restart the controller: still `standby` 10 s later, no process. Rocker off, then on:
     `brew`. Rocker off.
  3. **Power-on with the brew rocker on.** Startup mode Brew (the owner's setting). Brew rocker on. Unplug the module's
     USB-C and the ST-Link's USB together and plug both back together. Expect `brew` once the module's start-up check has
     decided (T-35) and no process; `gm.py shots` shows no new shot. Off mains nothing can pump either way; the log line to
     look for is the module's `was on when the controller link came up` on its serial port (optional, needs its USB-C on
     the PC and a terminal).
  4. **On mains, later:** nothing extra. Any controller restart with a rocker on (an update, a fault) should now leave the
     machine in Standby; if one ever wakes it, read `gm.py log` for the restart and tell the agent.

### T-70 The bootloader's `INFO` reports a rejection in the boot that wrote it (proposed)

- **Why:** found in T-58's review (PR 28). `boot_main.cpp` reads the slot states, programs `decide()`'s flag words (a
  rejection, a boot word), and then hands `runUpdate()` the states it read before those writes. In that boot the
  bootloader's `INFO` and its free slot ignore the rejection, so a module that asks then plans from stale states: it may
  send the rejected build again, or find it up to date. A build sent again is installed with a fresh header, which
  clears the rejection, so the build that was just rejected gets a new trial: that undoes the rule that a rejected
  build is never sent again on its own. Nothing confirmed is erased (this boot runs the receiver only when no slot can
  start), so the fallback is not at stake.
- **Do:** design and test the fix in the session that takes this card, likely together with T-51 (the bootloader
  cleanup). It is a bootloader change: it reaches the board only with an ST-Link flash (T-54 or later), and the J1
  format stays as it is (`test_frozen_link`).
- **Done when:** in the boot that rejected a slot, the bootloader's `INFO` and free slot match what flash holds, shown
  by a host test.

### T-75 Simulate the whole machine, including a controller update through the module (shelved)

- **Shelved** 2026-12-09 by the owner, once SQ-07 stage 4 had the BlackPill running in Renode on the PC. To revive it:
  set the status to `proposed`, answer SQ-07's open question Q3 (should it also cover the module's own update over
  Wi-Fi, SQ-05?), and split this card into one card per session below, since each one changes a firmware build
  (side-quest rule 4).
- **Why:** stage 4 simulates the BlackPill alone, with a Python stand-in for the module on J1
  (`sim-stm32/tests/module.py`). The module's real firmware runs only in `display-sim`, against a mock controller above
  the transport. So a controller update through the module (SQ-02), the J1 link itself and the controller log over
  Wi-Fi can still be checked only on the machine.
- **Do:** stage 5 of [side-quests/SQ-07-simulate-the-machine.md](side-quests/SQ-07-simulate-the-machine.md), in four
  sessions:
  - 5a: a `display-sim` variant (flag `GM_SIM_J1` beside `GAGGIMATE_SIM`) that builds the real J1 client and transport
    on a host socket to Renode's USART2 (1.5 to 2 agent days).
  - 5b: `GM_CONTROLLER_SLOTS` and `GM_REMOTE_LOG` in that variant, with the slot images embedded for the host (1).
  - 5c: the scenarios as Robot tests: a brew; a link drop; the controller log and console over the sim's web server; a
    controller update through the module; an update cut off part way (socket closed, a reset during an erase, a corrupt
    chunk); a revert after three failed trials of a slot image that stalls (2 to 3).
  - 5d: one command for the whole machine, and the docs (0.5).
- **Done when:** each scenario runs on the PC from one command, as a Robot test where possible, and AGENTS.md (Testing)
  says which claims such a run supports. The stock envs build as before.
