# HANDOVER: GaggiMate on the Gaggiuino PCB v3

Read this first. It tells you where the work stands, what is decided, what is
not, and what to do next. Evidence is in [LEDGER.md](LEDGER.md), the roadmap in
[PLAN.md](PLAN.md).

Written 2026-12-05 at the end of the research session.

## 1. In three sentences

The owner has a Gaggiuino GaggiaBoard V3 (BlackPill socketed in two 1x20
headers) and wants to run the open GaggiMate firmware on it with a simple,
non-round touch display. Research says it is feasible with little hardware
change: swap the STM32 BlackPill for an ESP32-S3 on an adapter that reproduces
GaggiMate Pro Rev 1.1's GPIOs, run the stock controller firmware with a new
board config, and use a separate ESP32-S3 with a square 480x480 touch panel as
the display, linked over the board's existing J1 UART connector. Nothing has been
built or tested, and a few hardware facts still need checking on the real board
(ADC chip, 5 V on the scale connector, pin map).

## 2. State of the repo

| Item | State |
|---|---|
| Fork | `gaggimate` under the owner's GitHub account (see `git remote -v`), **public**, forked from `jniebuhr/gaggimate` |
| Local clone | `%USERPROFILE%\pvyleta\gaggimate` (outside OneDrive; moved there on 2026-12-05). Shallow (depth 1). |
| Remotes | `origin` = the fork, `upstream` = `jniebuhr/gaggimate` |
| Branch | `gaggiuino-v3-port`, created from `master` at `459b16f` |
| Added files | `LEDGER.md`, `PLAN.md`, `HANDOVER.md` at the repo root. |
| Commits | `9b4a5ed` (the three docs) is on `origin/gaggiuino-v3-port`. Check `git status` for anything newer; later doc edits are committed only when the owner says so. |
| Git identity | Repo-local: the owner's name and their GitHub noreply address (the GitHub private-email setting rejects pushes with a real address). Not set globally. |
| Firmware changes | PLAN phase 3 items 1 to 4, committed on this branch: `GAGGIUINO_V3_ESP` in `ControllerConfig.h`, a fixed-board branch in `detectBoard()` (`GaggiMateController.cpp`, D-08) that first verifies the hardware (`GaggiuinoV3Check.cpp`, decisions in `BoardCheck.h`, unit-tested in `test/test_board_check`, L-129), two envs in `platformio.ini`, and an ADS1015 option in `ADSAdc.h/.cpp` (`-DGM_ADC_ADS1015`, D-07). `main.cpp` is stock. All behind build flags; the stock `controller` binary is byte-size identical to the baseline (L-125). The V3 build reads no ID: it checks that a MAX31855 and the expected ADS1x15 answer, so it still should only be flashed to the adapter. |
| Builds | PlatformIO Core is installed (`python -m platformio`). The stock `controller` and `display-headless-8m` envs build (see PLAN phase 0). So do `controller-gaggiuino-v3` (ADS1015: 728,665 B flash, 62,644 B RAM) and `controller-gaggiuino-v3-ads1115` (728,729 B, 62,644 B), no warnings. They are about 6 KB smaller than stock because the ID-detection loop is gone (L-128), even with the hardware check added. Nothing has run on hardware. |
| Tests | `pio test -e native` still cannot run here (no host `gcc`/`g++`). Instead the suites were compiled with a scratchpad `ziglang` compiler and the native env's flags: the new `test_board_check` (18 tests) and 7 of 8 older suites pass; `test_ota_loadtest` needs POSIX sockets. The V3 build now also verifies its hardware at boot (L-129): `detectBoard()` checks a MAX31855 and the ADS1x15 type, 3 tries, then restart. Builds: 728,665 B ADS1015 and 728,729 B ADS1115; stock unchanged. Docs: PLAN item 3 and the results table carry the new sizes. Nothing has run on hardware. |

Because the fork is public, anything committed and pushed is public. Ask before
pushing.

## 3. Decisions

Decided by the owner:

- Hardware is the socketed-BlackPill v3 board (D-01).
- The display should be a simple touch display, not the round one (D-02).
- The three documents go at the repo root, and the repo is a fork (D-06).
- The ADC is handled in firmware (`ADSAdc` patched for the ADS1015), not by swapping
  U4 (D-07).
- Board detection is skipped in the V3 build instead of adding a divider to the
  adapter (D-08). The owner picked the divider first, then switched to the patch.
- The RedPill (an existing ESP32-S3 board for this socket) is the plan, and no custom
  adapter will be built (D-09, ADAPTER.md). It is not ordered. The owner is still
  weighing whether to keep the current BlackPill with Gaggiuino instead; that question
  was open at the end of the session.

Proposed by the assistant and **not yet confirmed**:

- Run GaggiMate's controller firmware on an ESP32-S3 adapter in the BlackPill
  socket (D-03). The alternative, porting the controller to STM32, was rejected
  (D-04).
- Use a square 480x480 panel so the UI stays unchanged (D-05).

## 4. What research established (short form)

Full detail and sources: LEDGER.md.

- The V3 board is nearly a GaggiMate Pro in hardware terms: MAX31855 thermocouple,
  a 5 V I2C ADC for the pressure transducer, a zero-cross detector with an
  optotriac and triac pump drive, 5 V SSR outputs, a dual-HX711 scale connector,
  and a 4-pin UART connector (J1) with 5 V (LEDGER 2, 6).
- GaggiMate is two firmwares (controller and display) joined by BLE or a wired
  UART (LEDGER 4.1). Each board variant is one `ControllerConfig` struct of GPIO
  numbers (LEDGER 4.2, 4.3).
- Every signal on the V3 has a counterpart in the Pro Rev 1.1 pin table (LEDGER 7).
- Gaggiuino's current firmware is not open source; its legacy STM32 branch is
  (LEDGER 3).
- Every display GaggiMate supports is round, and the UI is hardcoded for 480x480
  (LEDGER 5).

## 5. Known problems still open

These will bite if ignored. Details and mitigations are in LEDGER section 8.

1. **ADC mismatch.** The V3 uses an ADS1015 per the legacy Gaggiuino firmware;
   GaggiMate hardcodes an ADS1115 (R-02). The firmware now supports both
   (D-07, L-127). The risk left is flashing the env that does not match U4, and that
   the ADS1015 path has never run on a real chip. Read U4 first (Q-01).
2. **5 V scale lines.** J8 powers the HX711 from 5 V and its data lines go straight
   to the MCU pins. ESP32-S3 pins are not 5 V tolerant (R-01).
3. **Board detection.** Stock firmware reboots forever with no matching config
   (R-05). The V3 build reads no ID (D-08). It checks that a MAX31855 and the
   expected ADS1x15 answer on the config's pins (L-129) and otherwise logs the
   reason and restarts, with every output still unconfigured. The checks are
   untested on hardware: if one fails on the real board, read the log line first,
   it names the check and the measured value. Flash only to the adapter.
4. **Unverified pin map.** It comes from the Eagle file (marked WIP), not from the
   physical board (R-10).
5. **Power.** Two possible 3.3 V sources and a USB back-feed path (R-06).
6. **Mains.** The board carries mains and the firmware controls a heater (R-08).

## 6. What to do next, in order

For an agent working in the repo (no hardware needed):

1. (Done: docs committed and pushed as `9b4a5ed`; PlatformIO installed; both stock
   baseline builds pass.) Ask the owner before committing or pushing anything new.
2. (Done, uncommitted: PLAN phase 3 items 1 to 4: board config, env, fixed board
   selection (D-08) and the ADS1015 patch (D-07). All build. Still open: run
   `pio test -e native` once a host compiler exists, and the owner's decision on
   committing and pushing.)
3. (No firmware decision is open now. The next firmware work is the display driver.)
4. Display driver (PLAN phase 6). The Waveshare ESP32-S3-Touch-LCD-4 is recommended
   (L-207, L-208): same RGB, I2C and touch pins as the existing Waveshare driver. Open
   before coding: its schematic and vendor example (ST7701 init, RGB timing, backlight),
   the touch IC, the link (the board has no TTL UART, so BLE first), the SD wiring and
   power. Waiting for the owner to confirm the panel (Q-03).

For the owner (needs the board):

1. Identify the chip on U4 (Q-01) and check the scale module's supply (Q-02).
2. Do the continuity checks of PLAN phase 1 against LEDGER 7.
3. Pick the display (Q-03) and decide on the adapter: order the RedPill or build your own
   (D-09, ADAPTER.md). Before ordering, check the solder jumper defaults in its gerbers.

## 7. Rules for whoever continues

- **Never** run or suggest live-mains tests without the safety setup in PLAN
  section 3. Do not weaken the controller's thermal-runaway or link-loss logic.
- **Do not push to `upstream`.** Upstream contributions need a signed CLA
  (`CONTRIBUTING.md`) and are not planned unless the owner says so (Q-07).
- **Treat search-engine snippets as leads.** Several early claims were wrong or
  contradictory until checked against the primary files. Mark new facts in the
  ledger with their status.
- **Keep the owner's private details out of the repo.** The fork is public.
- **Licences.** GaggiMate firmware is CC BY-NC-SA 4.0 (non-commercial,
  share-alike). The GaggiaBoard V3 files are CC0. Gaggiuino firmware is CC BY-NC
  4.0. Anything added here inherits CC BY-NC-SA 4.0.
- Follow `.editorconfig` (LF, 4 spaces in C/C++), use `scripts/format.sh`, and keep
  firmware changes in new files or behind the new build flag.

## 8. How to re-check the evidence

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

The BlackPill pin-to-header-position table is in the library section of the
same file: `deviceset name="BLACKPILL"`, `connects/connect` (`pin` to `pad`,
for example `PA0` to `P2$15`).

Gaggiuino legacy firmware facts (ADC class, zero-cross edge, pins):

```bash
SHA=bddc57a63552b921a9f54024e41bc04965fa8dd8
B=https://raw.githubusercontent.com/Zer0-bit/gaggiuino/$SHA
curl -sL $B/src/pindef.h
curl -sL $B/src/peripherals/pressure_sensor.cpp | head -20
curl -sL $B/src/peripherals/pump.h | grep -n ZC_MODE
```

GaggiMate facts are in this checkout (`459b16f`): see the file and line
references in LEDGER section 4 (`ControllerConfig.h`, `GaggiMateController.cpp`,
`ADSAdc.cpp`, `DimmedPump.cpp`, `Controller.cpp`).

## 9. Gotchas hit during the research

- `gh repo fork <repo> --clone` pulls the **full history, about 955 MB**, and was
  hours-slow on this connection. Use a shallow clone of the fork instead, and
  `git fetch --unshallow` only if history is really needed.
- `gh repo fork <repo> --remote` is rejected when a repository argument is given.
- Default branch names differ: `master` (GaggiMate), `main` (Gaggiuino,
  CoffeeHat uses `HEAD`), and the Gaggiuino source is on `release/stm32-blackpill`.
  The Gaggiuino `main` branch has no source (L-043).
- Python on this Windows console defaulted to cp1252 and crashed on some
  characters in fetched HTML. Use `sys.stdout.reconfigure(encoding="utf-8")`, and
  note that `python -I` ignores `PYTHONIOENCODING`.
- The working copy started in a OneDrive folder and was moved out. `mv` failed with
  "Device or resource busy" while the session's working directory was the clone
  itself; it worked after the session directory changed. There is no pre-existing
  `pvyleta` folder on this machine (the owner's request named one), so
  `%USERPROFILE%\pvyleta\` was created. Move it if they meant somewhere else.
- PlatformIO is not on PATH. Run it as `python -m platformio` (set `PYTHONUTF8=1` on
  Windows to avoid cp1252 console errors).
- `docs.gaggimate.eu/docs/sourcing` is a 404; the pages are `sourcing-pcb`, `pinout`,
  `flashing`.
- `core.autocrlf` is `true` on this machine. The repo's `.editorconfig` wants LF.
  Git normalises on commit, but check the diff for stray line-ending changes.

## 10. Glossary

| Term | Meaning |
|---|---|
| BlackPill | WeAct STM32F411 dev board with two 1x20 headers. The V3 board sockets one. |
| v3 vs v3.1/v4 | v3 sockets the BlackPill. v3.1 and v4 reportedly solder the STM32 on (UNVERIFIED, L-002). |
| ZC | Zero-cross detector. Gives the firmware the mains phase for pump dimming. |
| PSM | Pulse skip modulation, the library used to dim a vibration pump with a triac. |
| SSR | Solid-state relay (heater, valve). |
| ADS1015 / ADS1115 | 12-bit and 16-bit I2C ADCs. Same pinout family, different firmware setup. |
| HX711 | Load-cell amplifier used for the scale. |
| EEZ | EEZ Studio, the tool that generated the fixed 480x480 LVGL UI. |
| N8R8 | ESP32-S3 module with 8 MB flash and 8 MB octal PSRAM. |
| `ControllerConfig` | GaggiMate's per-board struct of GPIOs and capabilities. |
| Pro Rev 1.1 | The GaggiMate board whose GPIO numbers the adapter would reproduce. |

## 11. Resources

- GaggiMate repo: https://github.com/jniebuhr/gaggimate and docs at
  https://docs.gaggimate.eu (pinout, flashing, sourcing-pcb)
- GaggiMate hardware files: https://github.com/gaggimate/parts (not read)
- GaggiaBoard V3 and V4 hardware (CC0): https://github.com/banoz/CoffeeHat
- Gaggiuino: https://github.com/Zer0-bit/gaggiuino (source on the
  `release/stm32-blackpill` branch)
- GaggiMate contributors reach the maintainer on the project's Discord for the
  CLA (see `CONTRIBUTING.md`).

## 12. File map of this work

| File | Purpose |
|---|---|
| `LEDGER.md` | Facts with sources and status, pin map, risks, decisions, open questions |
| `PLAN.md` | Phased roadmap with gates, draft code, test steps, rollback |
| `ADAPTER.md` | The ESP32-S3 board for the BlackPill socket: RedPill findings, pin table, open items |
| `HANDOVER.md` | This file |
