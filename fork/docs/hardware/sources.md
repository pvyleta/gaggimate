# Sources for the hardware and the firmware

The external sources the fork's docs rest on: the repositories, with the commits they were read at, the documentation sites,
the datasheets and manuals, and what each is good for. It is for anyone who needs to check a claim at its source or find
where a fact came from. How the status words VERIFIED, DERIVED, UNVERIFIED and BENCH are used is in each doc's opening;
a search-engine snippet is never more than a lead and is marked UNVERIFIED wherever it is used.

## 1. Pinned repositories

| Short name | Repository and ref | Commit | Licence | Good for |
|---|---|---|---|---|
| `gm` | `jniebuhr/gaggimate` @ `master` | `459b16f` (2026-11-23) | CC BY-NC-SA 4.0 (stated in `README.md`; GitHub's API reports none) | GaggiMate's firmware: the upstream commit the fork started from |
| `ch` | `banoz/CoffeeHat` @ `HEAD` | `47d08f2` (2025-10-02) | CC0-1.0 (GitHub's API) | The GaggiaBoard V3's README and Eagle schematic: connectors, parts, the BlackPill header map, power and isolation ([gaggiuino-v3-board.md](gaggiuino-v3-board.md)) |
| `gg-legacy` | `Zer0-bit/gaggiuino` @ `release/stm32-blackpill` | `bddc57a` (2024-09-28) | Not read on this branch (it has a `LICENSE` file; the one on `main` is CC BY-NC 4.0) | Gaggiuino's legacy STM32 firmware, which the board was designed to run: pins (`src/pindef.h`), the pressure ADC class, the zero-cross edge, and its own safety checks ([modded-classic.md](modded-classic.md) section 3) |
| `gg-main` | `Zer0-bit/gaggiuino` @ `main` | `6d5594e` (2025-04-18) | CC BY-NC 4.0 (`LICENSE`) | Shows what the main branch holds: only a README, the licence, CI config and a logo, so the current firmware's source is not public (L-043) |
| `gg-docs` | `GAGGIUINO/gaggiuino.github.io` @ default branch | `6da98ab` (2026-11-13) | Not recorded | Gaggiuino's documentation: the install guides (`docs/learning/wiring-basics.md`, `docs/guides-stm32/3pln-stock-wiring-integration.md`, `docs/guides/machine-specific-guide.md`), the parts list in `docs/README.md`, the headless module (`docs/guides/interface-headless.md`) and the board and flashing guides (`docs/guides-stm32/pcb-guide.md`, `mcu-flashing.md`) ([modded-classic.md](modded-classic.md), [module.md](module.md)) |

Full commits:

| Short name | Commit |
|---|---|
| `gm` | `459b16fcb5ec35d0652d3036f5bf4049be7865c2` |
| `ch` | `47d08f2ea9fd151b9f994b2859b9594ec646e6f3` |
| `gg-legacy` | `bddc57a63552b921a9f54024e41bc04965fa8dd8` |
| `gg-main` | `6d5594ede5fe674a9756a2af6e803ab3d873c1b1` |
| `gg-docs` | `6da98ab25308c2340ff93f74cc1b1836a679bb18` |

A doc that cites a file in one of these writes `<short name>:<path>`, for example `gg-legacy:src/pindef.h`, and means the
pinned commit. Of the docs repository, the install guides were read at the pin; the headless, board and flashing pages
were read before it was pinned.

GaggiMate itself is this repository. The fork has merged upstream past `459b16f` since
([upstream-merge.md](../runbooks/upstream-merge.md) lists the merges), so a doc that describes GaggiMate's code reads it
in this checkout, not at the pin ([gaggimate.md](../architecture/gaggimate.md)).

## 2. Other sources

- **GaggiMate's documentation**, [docs.gaggimate.eu](https://docs.gaggimate.eu), read 2026-12-05, not pinned. Good for
  what upstream says about its own boards, flashing and parts: the pages `flashing`, `sourcing-pcb` and `pinout`
  (`docs/sourcing` is a 404).
- **The third-party Gaggiuino ESP32 loader**,
  [a4vgx7b2M/gaggiuino-esp32-loader](https://github.com/a4vgx7b2M/gaggiuino-esp32-loader), not affiliated with Gaggiuino,
  read 2026-12-05, not pinned. Its README is the only source for the screen's UART pins on an ESP32 and for running
  Gaggiuino headless on a generic N16R8. Its [issue #22](https://github.com/a4vgx7b2M/gaggiuino-esp32-loader/issues/22) is
  the owner's own build log, with the wiring diagram of the module, its cable and its SD breakout ([module.md](module.md)).
- **The STM32duino core and board file** installed with `ststm32@20.1.0` under `%USERPROFILE%\.platformio\packages\`. The
  platform version pinned in `fork/platformio.ini` fixes them. Good for the BlackPill's clock (L-139) and the core's
  behaviour that the port works around ([stm32-port.md](../architecture/stm32-port.md)).
- **`David-Huynh/gaggiuino-gaggimate`**, [another fork of GaggiMate](https://github.com/David-Huynh/gaggiuino-gaggimate)
  that builds the controller for the same BlackPill and pin map, read at its `master` on 2026-12-06, not pinned. Good for
  hardware findings worth comparing; not a drop-in for this fork ([gaggimate.md](../architecture/gaggimate.md) section 8,
  L-156).
- **WeAct Studio's BlackPill schematics**, [WeActStudio/WeActStudio.MiniSTM32F4x1](https://github.com/WeActStudio/WeActStudio.MiniSTM32F4x1)
  `Hardware/`, read 2026-12-10, not pinned: `MiniF4x1Cx_V31 SchDoc.pdf` and, under `legacy version/`, V1.3 and V2.0. Good
  for what sits on a BlackPill's pins: the LED on PC13, the KEY button on PA0, the crystal
  ([gaggiuino-v3-board.md](gaggiuino-v3-board.md) section 3.1). Other makers' BlackPills may differ.
- **The Gaggia Classic's user manual** (the manualsdir.com and manualslib.com copies) and **Whole Latte Love's**
  [Gaggia Classic Pro support page](https://www.wholelattelove.com/pages/support-product/gaggia-classic-pro). Good for
  operating the machine ([gaggia-classic.md](gaggia-classic.md)). The owner's machine is a Classic, not a Classic Pro.

## 3. Datasheets and manuals

Cited where a derivation rests on a part's limits:

| Document | Cited for | Where |
|---|---|---|
| STM32F411 datasheet (DocID026289 Rev 7, the copy in WeAct's repository below) | The internal pull-up's range (30 to 50 kohm), against the board's pull-downs at power-up; the reset's delay at power-up (tRSTTEMPO, 0.5 to 3 ms); PC13 to PC15 sinking at most 3 mA and never sourcing current, and PC13's RTC functions surviving a reset (notes 2 and 3 to the pin table) | [hazard log](../safety/hazard-log.md), H-04; [gaggiuino-v3-board.md](gaggiuino-v3-board.md) sections 3.1 and 4.3 |
| ST reference manual RM0383 (STM32F411) | Whether a flash erase stalls only reads, and whether a system reset stops a running watchdog. Not fetched (larger than the fetch tool's 10 MB limit); the design depends on neither | [firmware-update.md](../architecture/firmware-update.md) sections 2 and 12 |
| ARMv7-M Architecture Reference Manual (DDI 0403C) | The MPU, and the fault status registers in the post-mortem record | [faults-and-watchdog.md](../architecture/faults-and-watchdog.md) sections 4 and 5 |
| MOC3021M datasheet | The optotriac's LED current to fire (up to 15 mA) | [hazard log](../safety/hazard-log.md), H-04 |
| Mean Well IRM-10-5 datasheet | The board's 5 V supply: rated for 3 kVAC from input to output, which makes a PC on the BlackPill's USB-C acceptable (Q-06) | [gaggiuino-v3-board.md](gaggiuino-v3-board.md); the answer to Q-06 in the [lab notebook](https://github.com/pvyleta/gaggimate/blob/af00354380dc69c1cce3a35434cf4e38e47eb52e/fork/docs/lab-notebook/handover-2026-12-09.md) |

## 4. Not read

- `gaggimate/parts`, GaggiMate's hardware files.
- The schematics of the GaggiaBoard V3.1 and V4 (the V4 README was read; [gaggiuino-v3-board.md](gaggiuino-v3-board.md)).
- The current Gaggiuino firmware, for the STM32 and the ESP32, which is closed source (L-043, L-044).

## 5. Re-checking a fact

The commands that fetch the V3 schematic and the legacy firmware at their pins, and a script that lists the schematic's
nets on the BlackPill, are in [testing.md](../development/testing.md) section 7.
