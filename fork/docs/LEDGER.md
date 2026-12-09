# LEDGER: GaggiMate on the Gaggiuino PCB v3 (drop-in software swap)

Evidence, decisions and open risks for running GaggiMate on the owner's existing Gaggiuino
hardware without hardware or cable changes. Companion files: [PLAN.md](PLAN.md) (what to
do), [HANDOVER.md](HANDOVER.md) (where things stand), [GitHub Issues](ISSUES.md) (the work, one issue per agent
session), [STM32-PORT.md](STM32-PORT.md) (the controller build for the BlackPill),
and the issues labelled `shelved` (ideas set aside).

As of 2026-12-07. Branch `master` (until 2026-12-07 `stm32-blackpill-spike`, D-13). Hardware results and remaining bench checks are marked on the individual entries.

## How to read this ledger

The entries are files in [fork/docs/ledger/](ledger/), one per ID: facts (`L-`), risks (`R-`), decisions (`D-`) and questions
(`Q-`). Each pull request adds files rather than rows at the end of the same table, so parallel pull requests do not
conflict (D-T74-1). This file keeps the sources, the tables without IDs (header map, gap analysis, pin map), the dead ends,
and the section headings that each fact names in its **Section** field.

- `python fork/scripts/docs/index.py ledger` lists the entries; `--kind R` keeps the risks, `--section 6` the facts of
  section 6 (`--section 2` includes 2.1 to 2.5), `--full` stops shortening the text.
- A new entry is numbered within the card that adds it: `L-T<card>-<n>` for facts, likewise `R-`, `D-` and `Q-`, counting
  from 1 in each card and kind. Two sessions never pick the same number. IDs from before (`L-185`, `D-20`) stay as they
  are. [fork/docs/ledger/README.md](ledger/README.md) shows the file format.
- Do not add rows to this file: CI's `doc-refs` job fails on an entry defined here.

Every claim carries a status:

| Status | Meaning |
|---|---|
| **VERIFIED** | Read directly from a primary source (file at a pinned commit, build output, installed package source) during this work. |
| **DERIVED** | Computed or inferred from VERIFIED facts. The reasoning is stated. Re-check before relying on it. |
| **UNVERIFIED** | Came from a web-search snippet, memory, or a guess. Treat as a lead only. |
| **BENCH** | Can only be settled with the physical board, a multimeter or a logic analyser. |

Source paths are `repo:path@sha7`. Pinned commits are in the next section.

IDs are stable. On 2026-12-06 the entries that only served shelved ideas were removed: L-105,
L-111, L-113, the Pro Rev 1.1 pin table, L-130, L-131, L-133, L-200 to L-209, the ESP32
adapter pin map, R-01, R-06, R-11 to R-14, D-02 to D-05, D-09, Q-03, Q-04, Q-07 and Q-08.
They are on the branches named in the issues labelled `shelved`.

## 1. Sources

| Short name | Repo and ref | SHA | Licence | Used for |
|---|---|---|---|---|
| `gm` | `jniebuhr/gaggimate` @ `master` | `459b16f` (2026-11-23) | CC BY-NC-SA 4.0 (stated in `README.md`; GitHub API reports none) | Firmware |
| `ch` | `banoz/CoffeeHat` @ `HEAD` | `47d08f2` (2025-10-02) | CC0-1.0 (GitHub API) | GaggiaBoard V3 README and Eagle schematic |
| `gg-legacy` | `Zer0-bit/gaggiuino` @ `release/stm32-blackpill` | `bddc57a` (2024-09-28) | Not read on this branch (it has a `LICENSE` file; the `main` one is CC BY-NC 4.0) | Legacy STM32 firmware: pins, ADC class, zero-cross edge |
| `gg-main` | `Zer0-bit/gaggiuino` @ `main` | `6d5594e` (2025-04-18) | CC BY-NC 4.0 (`LICENSE`) | Confirms what the main branch contains |

Not pinned, read on 2026-12-05: `docs.gaggimate.eu`, the Gaggiuino docs repo
`GAGGIUINO/gaggiuino.github.io`, the third-party loader `a4vgx7b2M/gaggiuino-esp32-loader`
(README and issue #22). Read on 2026-12-06: the STM32duino core and board file installed by
`ststm32@20.1.0` under `%USERPROFILE%\.platformio`. Search-engine snippets are marked
UNVERIFIED throughout.

Not read: `gaggimate/parts` (GaggiMate's hardware files), the GaggiaBoard V3.1 and V4
schematics, the closed-source current Gaggiuino firmware.

## 2. Gaggiuino GaggiaBoard V3 (unchanged hardware)

### 2.1 Identity and revision

Facts: the `fork/docs/ledger/` files whose **Section** is 2.1 (`python fork/scripts/docs/index.py ledger --section 2.1`).

### 2.2 Parts on the board

Facts: the `fork/docs/ledger/` files whose **Section** is 2.2 (`python fork/scripts/docs/index.py ledger --section 2.2`).

### 2.3 Connectors

| Connector | Pins (as drawn) | Status |
|---|---|---|
| J1 (JST, 4 pin) | 1 = 5 V, 2 = UART2_RX (PA3), 3 = UART2_TX (PA2), 4 = GND. Intended for the Nextion; the headless module uses it now (L-134, L-135). | VERIFIED |
| J2 (Qwiic) | 1 = GND, 2 = 3.3 V, 3 = SDA, 4 = SCL (I2C1). | VERIFIED |
| J4 (3.5 mm) | 1 = T-, 2 = T+. | VERIFIED |
| J5 (JST, 2 pin) | 1 = GND, 2 = PB15. | VERIFIED |
| J6 (JST, 3 pin) | 1 = 5 V, 2 = GND, 3 = pressure signal to ADC AIN0. | VERIFIED |
| J7 (JST, 3 pin) | 1 = GND, 2 = PC15 (steam), 3 = PC14 (brew). | VERIFIED |
| J8 (JST, 5 pin) | 1 = PB8, 2 = PB0, 3 = GND, 4 = 5 V, 5 = PB9. Scale CLK is PB0. | VERIFIED |
| J9 (JST, 3 pin) | 1 = GND, 2 and 3 = switched 5 V (SSR outputs). | VERIFIED |
| J10, J11 | Mains in. | VERIFIED |
| J12, J13 | Pump and 3-way valve (mains side). | VERIFIED |
| J27 (JST, 6 pin) | 1 = 3.3 V, 2 = UART1_RX (PA10), 3 = UART1_TX (PA9), 4 = GND, 5 = NRST, 6 = BOOT1 (PB2). | VERIFIED |

### 2.4 BlackPill header map

From the `BLACKPILL` device in the schematic library. `P1` is one 1x20 header,
`P2` the other. The numbers match the usual WeAct BlackPill pinout.

| Header | Pins 1 to 20 |
|---|---|
| P1 | 1 PB12, 2 PB13, 3 PB14, 4 PB15, 5 PA8, 6 PA9, 7 PA10, 8 PA11, 9 PA12, 10 PA15, 11 PB3, 12 PB4, 13 PB5, 14 PB6, 15 PB7, 16 PB8, 17 PB9, 18 5V, 19 GND, 20 3V3 |
| P2 | 1 5V, 2 GND, 3 3V3, 4 PB10, 5 PB2, 6 PB1, 7 PB0, 8 PA7, 9 PA6, 10 PA5, 11 PA4, 12 PA3, 13 PA2, 14 PA1, 15 PA0, 16 NRST, 17 PC15, 18 PC14, 19 PC13, 20 VB |

Status: VERIFIED against the schematic. The BlackPill in the socket keeps these pins, so the
firmware uses the STM32 pin names directly (section 8).

### 2.5 Power and isolation

Facts: the `fork/docs/ledger/` files whose **Section** is 2.5 (`python fork/scripts/docs/index.py ledger --section 2.5`).

## 3. Legacy Gaggiuino firmware (what the board was designed to run)

Facts: the `fork/docs/ledger/` files whose **Section** is 3 (`python fork/scripts/docs/index.py ledger --section 3`).

## 4. The owner's headless module (unchanged hardware)

Facts: the `fork/docs/ledger/` files whose **Section** is 4 (`python fork/scripts/docs/index.py ledger --section 4`).

## 5. GaggiMate (the firmware being ported)

### 5.1 Architecture and headless mode

Facts: the `fork/docs/ledger/` files whose **Section** is 5.1 (`python fork/scripts/docs/index.py ledger --section 5.1`).

### 5.2 Board selection

Facts: the `fork/docs/ledger/` files whose **Section** is 5.2 (`python fork/scripts/docs/index.py ledger --section 5.2`).

### 5.3 Drivers and libraries

Facts: the `fork/docs/ledger/` files whose **Section** is 5.3 (`python fork/scripts/docs/index.py ledger --section 5.3`).

### 5.4 Prior art

Facts: the `fork/docs/ledger/` files whose **Section** is 5.4 (`python fork/scripts/docs/index.py ledger --section 5.4`).

## 6. The STM32 port (controller on the BlackPill)

Facts: the `fork/docs/ledger/` files whose **Section** is 6 (`python fork/scripts/docs/index.py ledger --section 6`).

## 7. Gap analysis: the owner's hardware versus GaggiMate

| Area | Owner's hardware | GaggiMate upstream | How the port covers it |
|---|---|---|---|
| Controller MCU | STM32F411 BlackPill, no radio | ESP32-S3 | STM32 port (L-137, D-11). No BLE, no controller OTA, RAM-only preferences. |
| Display unit | Generic ESP32-S3 N16R8 headless module on J1, UART GPIO17/18, SD breakout on 10 to 13 (L-135) | Headless PCB: UART 43/44, SD 39 to 42 | `env:display-headless-n16r8` sets the pins with build flags (D-10). |
| Link | J1, USART2 (PA2/PA3): 5 V, TX, RX, GND | UART (L-102) or BLE | UART only, same cable. Both ends change firmware together (L-134). |
| Thermocouple | MAX31855K on SPI1 | MAX31855 | Pin names only. |
| Pressure ADC | ADS1015 expected (L-041), 5 V, 0x48 | ADS1115 hardcoded (L-120) | Patched (D-07, L-127). Chip on U4 not yet read (Q-01). |
| Pump | Optotriac + triac, zero-cross, FALLING | PSM dimming, zero-cross, FALLING | Same scheme. Last PSM argument 4 versus 6 (L-122). |
| Heater, valve, SSR2 | PA15, PC13, PA8 | `heaterPin`, `valvePin`, `altPin` | Pin names only. SSR2 is the grinder relay (L-126). |
| Scale | None fitted on J8 (L-003) | Dual HX711, or a Bluetooth scale on the display | The hardware scale disables itself at boot (L-140). A Bluetooth scale can be added later without wiring. Weight targets without a scale use the virtual scale, enabled in the module's build (L-141, D-12). |
| ToF, LED controller | None fitted | Add-ons on the 4-pin peripheral port | Port disabled in the V3 config, probing compiled out (L-140). |
| Switches | PC14, PC15, dry contacts | `INPUT_PULLUP` inputs (L-123) | Pin names only. |
| Pressure transducer | Not checked (Q-11) | 0 to 16 bar by default | A setting (L-124). |
| Board detect | None | Divider on GPIO11 / GPIO40 | Skipped, with a hardware check instead (D-08, L-128, L-129). |
| Updates | Gaggiuino, flashed over USB | Web flasher and web UI OTA from upstream releases | USB only: DFU for the BlackPill, esptool for the module. The module's update check now follows the fork's releases and offers no controller update (L-145), but no release exists yet (T-03): keep flashing over USB. |

## 8. Controller pin map (`GAGGIUINO_V3_STM32`)

The firmware uses the board's own STM32 pins, so the map is the schematic read straight
across. DERIVED from sections 2.2 to 2.4; it agrees with the legacy Gaggiuino `pindef.h`
(L-040), the firmware this board was designed for.

| Signal | STM32 pin (V3 net) | BlackPill header pin | Connector | Config field | Legacy Gaggiuino |
|---|---|---|---|---|---|
| Heater SSR1 | PA15 | P1 10 | J9 | `heaterPin` | heater relay PA15 |
| SSR2 (grinder relay) | PA8 | P1 5 | J9 | `altPin` | not in `pindef.h` (README: SSR2) |
| Pump triac drive | PA1 | P2 14 | J12 (via triac) | `pumpPin` | dimmer PA1 |
| Zero-cross sense | PA0 | P2 15 | none | `pumpSensePin` | ZC PA0 |
| Valve SSR | PC13 | P2 19 | J13 (via K1) | `valvePin` | valve PC13 |
| ADC I2C SCL / SDA | PB6 / PB7 | P1 14 / P1 15 | U4, J6 sensor | `pressureScl` / `pressureSda` | I2C1 |
| MAX31855 SCK / MISO / CS | PA5 / PB4 / PA6 | P2 10 / P1 12 / P2 9 | J4 | `maxSckPin` / `maxMisoPin` / `maxCsPin` | PA5 / PB4 / PA6 |
| Brew switch | PC14 | P2 18 | J7 pin 3 | `brewButtonPin` | brew PC14 |
| Steam switch | PC15 | P2 17 | J7 pin 2 | `steamButtonPin` | steam PC15 |
| Scale CLK / D1 / D2 (nothing fitted; keep, L-140) | PB0 / PB8 / PB9 | P2 7 / P1 16 / P1 17 | J8 pins 2, 1, 5 | `scaleClkPin` / `scaleDat0Pin` / `scaleDat1Pin` | HX711 PB0 / PB8 / PB9 |
| Display link RX / TX | PA3 / PA2 | P2 12 / P2 13 | J1 pins 2 / 3 | `ext4Pin` / `ext5Pin` (USART2) | Nextion on USART2 |
| Fault blink | PB1 | P2 6 | none (spare net) | `LED_BUILTIN` override | none |
| Log | USB-C on the BlackPill (CDC) | | | | |

Not used: J5 (PB15), J27 (USART1), the Qwiic bus beyond the shared I2C1, I2C2, SPI MOSI (PA7).

## 9. Risk register

Risks: `fork/docs/ledger/R-*.md` (`python fork/scripts/docs/index.py ledger --kind R`).

## 10. Decision log

Decisions: `fork/docs/ledger/D-*.md` (`python fork/scripts/docs/index.py ledger --kind D`).

## 11. Open questions

The questions moved to GitHub Issues on 2026-12-09, labelled `question` ([ISSUES.md](ISSUES.md)).

## 12. Negative results and dead ends

- No Gaggiuino to GaggiMate conversion guide exists in the places checked, and nobody was
  found running GaggiMate on a Gaggiuino board (L-132).
- The official Gaggiuino hardware pages were not found by search. The CoffeeHat repo (by the
  author of the V3 board) is the authoritative hardware source.
- A full-history clone of the GaggiMate repo is about 955 MB (GitHub API `size` of
  978,447 KB) and was too slow here. The current tree is about 19 MB.
- Search snippets conflicted about whether "v3" means a socketed or onboard MCU. The
  schematic settles it for the V3 Eagle file; the owner confirmed their board is socketed.
