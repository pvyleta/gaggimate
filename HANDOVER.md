# HANDOVER: GaggiMate on the Gaggiuino PCB v3

Read this first. It tells you the goal, where the work stands and what to do next. Evidence
is in [LEDGER.md](LEDGER.md), the roadmap in [PLAN.md](PLAN.md), the agent work queue in
[TASKS.md](TASKS.md), the controller build in [STM32-PORT.md](STM32-PORT.md), ideas set aside
in [SHELVED.md](SHELVED.md).

Rewritten 2026-12-06, when the owner narrowed the goal (D-11) and the docs were cleaned up
to match.

## 1. In three sentences

The owner has an official Gaggiuino PCB v3 with a socketed STM32F411 BlackPill (from the
official Gaggiuino distribution) and a generic ESP32-S3 N16R8 headless module on J1, and wants GaggiMate on
it as a **drop-in software swap: no cable or hardware changes**. The BlackPill runs
GaggiMate's controller through an STM32 port (`env:controller-stm32-blackpill`), and the
module runs GaggiMate's headless display firmware with its existing pins
(`env:display-headless-n16r8`), linked over the existing J1 cable. Both firmwares build;
nothing has run on hardware, and the STM32 port's run-time behaviour is the main open risk.

## 2. State of the repo

| Item | State |
|---|---|
| Fork | Under the owner's GitHub account (see `git remote -v`), **public**, forked from `jniebuhr/gaggimate`. Anything pushed is public. |
| Local clone | `%USERPROFILE%\pvyleta\gaggimate` (outside OneDrive). Shallow. Remotes: `origin` = the fork, `upstream` = `jniebuhr/gaggimate`. |
| Active branch | `stm32-blackpill-spike`. The name is historical; this is the main branch of the work now. Not pushed. On top of the shared history (`d3f1058`): `8904bfa` the STM32 build, `afa97d9` the headless module env (D-10), `45abf1a` the STM32 build as the only V3 target, `ba6627a` the docs cleanup, then the TASKS.md commit. |
| Commits | Agents commit one card at a time (TASKS.md protocol). Nobody pushes unless the owner asks. |
| Shelved branches | Local only: `shelved/redpill-adapter` (`d3f1058`) and `shelved/square-display` (`3366b74`). See SHELVED.md. |
| Other branches | `gaggiuino-v3-port` (= `shelved/square-display`, checked out in the worktree `.worktrees/display`); `origin/gaggiuino-v3-port` is at `d3f1058`. `master` = upstream `459b16f`. |
| Firmware changes | All behind build flags; the stock `controller` binary is byte-identical to the baseline (735,153 B). Controller: `GAGGIUINO_V3_STM32` in `ControllerConfig.h`, fixed board selection with a hardware check (`detectBoard()`, `GaggiuinoV3Check.cpp`, `BoardCheck.h`), ADS1015 option in `ADSAdc` (`-DGM_ADC_ADS1015`), the shim library `ports/stm32/stm32_compat`, `scripts/stm32_sources.py`, a FreeRTOS start-up in `src/controller/main.cpp`, a fail-safe that drives the outputs off in every fault path (`src/controller/stm32_failsafe.cpp`, `GaggiuinoV3Outputs.h`, T-04), a task watchdog: loop, heater, thermocouple, ADC and pump tasks mark themselves alive and a top-priority supervisor reloads `IWatchdog` only while all marks are fresh (`src/controller/stm32_task_watchdog.cpp`, `ports/stm32/stm32_compat/src/gm_task_watchdog{,_logic}.h`, guarded marks in four peripheral task loops, T-05, L-147), bring-up diagnostics behind `GM_STM32_DIAG` (on in the env): a priority-0 task logs every task's stack margin, the heap, the main stack, ADC timing and the watchdog's mark gaps over USB CDC every 10 s and never waits for the host (`src/controller/stm32_diag.cpp`, `gm_diag{,_logic}.h`, T-06, L-148), and a log that never waits for the host either: `gm_log` and the diagnostics write through `gm_usb_try_write()`, which queues a line only if the whole line fits the USB queue (4 packets) and otherwise drops and counts it (`esp_compat.cpp`, `gm_usb_log{,_logic}.h`, T-17, L-149), and the T-07 cleanups: the UART OTA receiver is replaced by one that only refuses, with the same answers and no task, queue or buffers (`UartOtaReceiverStm32.cpp`, `UartOtaRefusal.h`, `scripts/stm32_sources.py`, L-150), an exact-typed `Wire1.begin` in the shim, and the `USB_*_STRING` flags the core reads, and a fault post-mortem (T-15, L-151, L-152): after the outputs are off every stop writes why it stopped (reason, IPSR, stacked PC/LR or caller, fault status registers, stalled task) into the RTC backup registers, `setup()` reads and clears it and the RCC reset flags, and a priority-0 task `postmortem` reports both each time a terminal opens the port (`src/controller/stm32_postmortem.cpp`, `gm_postmortem{,_logic}.h`); the 32 unused interrupt vectors are aliases of the stop; `-DGM_STM32_TEST_FAULT=1`/`=2` (off by default) faults on purpose for T-12, and a paced `S` status dump (T-18, L-153): the dump's lines go into a 2 KB backlog (`gm_log_burst_*`, `esp_compat.cpp`, `gm_log_backlog_logic.h`, two guarded calls in `GaggiMateController::handleSerialCommand`) and the loop task sends as many whole lines as the USB queue takes after each pass. Display: `GM_HEADLESS_*_PIN` flags in `HeadlessDriver.h`; `GM_OTA_RELEASE_URL`, `GM_OTA_DISPLAY_FIRMWARE`, `GM_OTA_DISPLAY_FILESYSTEM` (`WebUIPlugin.h`) and `GM_OTA_NO_CONTROLLER_UPDATE` (`GitHubOTA.h`) for the update path (T-02, L-145; the stock `display-headless-8m` binary is unchanged). |
| Builds (2026-12-06) | `controller-stm32-blackpill` 157,012 B flash / 24,460 B RAM (with the T-04 fail-safe, the T-05 task watchdog, the T-06 diagnostics, the T-17 non-blocking log, the T-07 cleanups, the T-15 post-mortem and the T-18 paced dump; 26 warning lines, none of them ours); `controller` (stock) 735,153 B / 61,812 B; `display-headless-n16r8` 3,081,789 B / 83,124 B with the virtual scale (D-12), the real web UI (T-01; `web_ui.bin` 786,236 B, git-ignored, built with Node v26.13.1) and the fork update flags (T-02); `display-headless-8m` (stock) 3,074,077 B / 82,652 B with the real web UI. All SUCCESS. |
| Tests | `python -m platformio test -e native` runs here since T-09 (2026-12-06; WinLibs GCC 16.2.0 from winget, its `bin` on the user PATH; `[env:native]` unchanged): **14 of 15 suites pass, 185 test cases, 0 failed**, about 18 s. That includes every suite first run by hand with zig: `test_board_check` (18 tests), `test_task_watchdog` (20, T-05), `test_diag_logic` (10, T-06), `test_usb_log_logic` (14, T-17), `test_uart_ota_refusal` (9, T-07), `test_postmortem_logic` (30, T-15) and `test_log_backlog` (8, T-18). `test_ota_loadtest` does not build on Windows (needs POSIX sockets, `arpa/inet.h`); it runs on Linux through `scripts/ota_testbench.sh`. Per-suite counts: LEDGER L-129. |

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

## 4. Known problems still open

Details and mitigations: LEDGER section 9.

1. **STM32 port run-time behaviour (R-16).** It compiles; nobody has run it. The fault paths
   now drive the outputs off (T-04, built, not run), and a task watchdog checks the loop, heater,
   thermocouple, ADC and pump tasks (T-05, built, not run), and a low-priority task logs stack, heap, ADC timing and
   mark gaps for the bench (T-06, built, not run; STM32-PORT.md section 10), and no task waits for the USB host when it logs (T-17, built, not run), and every stop is reported with the reset cause after the restart (T-15, built, not run; STM32-PORT.md section 11).
   Then stack sizes, ADC timing and the UART receive path need bench time. STM32-PORT.md
   sections 6, 7 and 10.
2. **Web UI updates (R-17).** Fixed in firmware by T-02 (L-145, built, not run): the
   module's update check follows the fork's releases, downloads
   `display-headless-n16r8-firmware.bin` and never offers a controller update. The fork has
   no release yet. T-03 added `scripts/release_fork.sh` (dry-run checked; steps and tag scheme
   in [RELEASES.md](RELEASES.md)); tagging and publishing the first release, proposed
   `v2.0.0`, is the owner's call (Q-15). Until a release exists and is tried on the bench:
   flash over USB only.
3. **ADC chip (R-02).** The env builds for the ADS1015 the board was designed for. U4 is not
   yet read (Q-01).
4. **BlackPill clock (R-18, low).** The env assumes the WeAct board's 25 MHz crystal (L-139).
   The owner's BlackPill came from the official Gaggiuino distribution, so this is likely
   fine; check the crystal only if USB or the UART misbehave.
5. **Module bench checks (R-19, R-20).** That GPIO17 is TX (swap two flags if not), and that
   1-bit SD_MMC reads the SPI-wired SD breakout (if not, shot history stays on flash).
6. **Rollback (R-21).** Back up the module's flash and keep the Gaggiuino files before the
   first flash.
7. **Mains (R-08).** The board carries mains and the firmware controls a heater.

## 5. What to do next

Every card that needs no machine is done. The next steps are T-10 and T-11, with the owner at
the machine; [AT-THE-MACHINE.md](AT-THE-MACHINE.md) is the owner's checklist for them.

Take the next card from [TASKS.md](TASKS.md) and follow its protocol: one card per session.
T-16 (paused) is the only card that needs no machine; T-10 needs the
owner at the machine and can start now. The bring-up cards (T-12 to T-14) wait for the machine facts (T-10) and
the backups (T-11); T-04 to T-07, T-15, T-17 and T-18 are done.

## 6. Rules for whoever continues

- **No hardware or cable changes.** If a step needs one, record it as a blocker (PLAN
  section 1).
- **Never** run or suggest live-mains tests without the setup in PLAN section 3. Do not
  weaken the controller's thermal-runaway or link-loss logic.
- **Do not push to `upstream`.** Push to the fork only when the owner says so.
- **Keep the owner's private details out of the repo.** The fork is public.
- **Treat search-engine snippets as leads.** Mark new facts in the ledger with their status.
- **Licences.** GaggiMate firmware is CC BY-NC-SA 4.0 (non-commercial, share-alike). The
  GaggiaBoard V3 files are CC0. Gaggiuino firmware is CC BY-NC 4.0. Anything added here
  inherits CC BY-NC-SA 4.0.
- Follow `.editorconfig` (LF, 4 spaces in C/C++), use `scripts/format.sh`, and keep firmware
  changes behind build flags or in `ports/stm32`.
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
- `gh repo fork --clone` pulls the full history, about 955 MB. Use shallow clones.
- Default branch names differ: `master` (GaggiMate), `main` (Gaggiuino; source is on
  `release/stm32-blackpill`), `HEAD` (CoffeeHat).
- Python on this Windows console defaulted to cp1252 and crashed on some characters in fetched
  HTML. Use `sys.stdout.reconfigure(encoding="utf-8")`; `python -I` ignores
  `PYTHONIOENCODING`.
- Actions are enabled on the fork. Pushing the branch starts `ota-testbench.yml` and `check.yml`
  there, and pushing a `v*` tag also starts upstream's `build.yml`, which needs secrets the fork
  lacks and is expected to fail (RELEASES.md section 4, proposed card T-16).
- `python -m platformio test -e native` needs `gcc`/`g++` on PATH. Here they come from WinLibs (winget
  `BrechtSanders.WinLibs.POSIX.UCRT`, T-09), and its `bin` is on the user PATH, so a shell opened before the install does not see it:
  in Git Bash, `export PATH="$LOCALAPPDATA/Microsoft/WinGet/Packages/BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe/mingw64/bin:$PATH"`.
  `test_ota_loadtest` cannot build on Windows (POSIX sockets); run `python -m platformio test -e native -i test_ota_loadtest` there (exit 0, 185 cases).
- `core.autocrlf` is `true` on this machine. The repo's `.editorconfig` wants LF. Git
  normalises on commit, but check the diff for stray line-ending changes.
- `docs.gaggimate.eu/docs/sourcing` is a 404; the pages are `sourcing-pcb`, `pinout`,
  `flashing`.

## 9. Glossary

| Term | Meaning |
|---|---|
| BlackPill | STM32F411 dev board with two 1x20 headers (WeAct design; clones exist). The V3 board sockets one. |
| Headless | GaggiMate's display firmware without a screen: Wi-Fi, web UI, profiles. Gaggiuino has its own, incompatible headless firmware. |
| J1 | The board's 4-pin UART connector (5 V, RX, TX, GND), once for the Nextion, now for the headless module. |
| DFU | The STM32's ROM USB bootloader (BOOT0 held at reset). |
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
| `HANDOVER.md` | This file |
| `PLAN.md` | Phases with gates, rollback |
| `TASKS.md` | The agent work queue: one card per session, with the protocol every agent follows |
| `AT-THE-MACHINE.md` | The owner's checklist for the sessions at the machine (T-10, T-11, then T-12) |
| `LEDGER.md` | Facts with sources and status, pin map, risks, decisions, open questions |
| `RELEASES.md` | How the module finds updates on the fork, the proposed tag scheme (T-02), and how to publish a fork release with `scripts/release_fork.sh` (T-03) |
| `STM32-PORT.md` | The controller build for the BlackPill: what it took, what is stubbed, run-time risks, review |
| `SHELVED.md` | Ideas set aside and the branches that hold them |
