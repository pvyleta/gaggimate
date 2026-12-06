# LEDGER: GaggiMate on the Gaggiuino PCB v3 (drop-in software swap)

Evidence, decisions and open risks for running GaggiMate on the owner's existing Gaggiuino
hardware without hardware or cable changes. Companion files: [PLAN.md](PLAN.md) (what to
do), [HANDOVER.md](HANDOVER.md) (where things stand), [TASKS.md](TASKS.md) (one card per agent
session), [STM32-PORT.md](STM32-PORT.md) (the controller build for the BlackPill),
[SHELVED.md](SHELVED.md) (ideas set aside).

As of 2026-12-06. Branch `stm32-blackpill-spike`. Nothing in this file has been tested on
real hardware.

## How to read this ledger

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
They are on the branches named in SHELVED.md.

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

| ID | Fact | Status | Source |
|---|---|---|---|
| L-001 | The V3 schematic has a `BLACKPILL` part (U1) in a socket, not an onboard STM32. The PCBWay listing also asks for two 1x20 2.54 mm female headers for U1. | VERIFIED (schematic), UNVERIFIED (PCBWay) | `ch:Hardware/GaggiaBoard_V3/EAGLE/GaggiaBoard_V3.sch` |
| L-002 | Community listings say PCB v3.1 and v4 have the STM32 soldered on and are not drop-in with v3. The V4 README mentions USB-C (J15) and SWD (J27). | UNVERIFIED (listings), VERIFIED (V4 README) | `ch:Hardware/GaggiaBoard_V4/README.md` |
| L-003 | The owner confirmed (2026-12-05) their board is the official socketed-BlackPill v3. Its BlackPill is an STM32F411 BlackPill from the official Gaggiuino distribution of the PCB v3 era, which the owner calls "Gen 2" (2026-12-06). The owner has no hardware scale, no ToF distance sensor and no LED controller (2026-12-06). | VERIFIED (user statement) | Conversation |
| L-004 | The V3 README is marked "WIP". The real board may differ from the Eagle file in small ways. | VERIFIED | `ch:Hardware/GaggiaBoard_V3/README.md` |

### 2.2 Parts on the board

| ID | Fact | Status | Source |
|---|---|---|---|
| L-010 | U1 BlackPill (STM32F411), U2 MAX31855K thermocouple amplifier, U4 ADC drawn as `ADC_ADS1015`, U5 TXS0102 level shifter, IC1 LD117AS33 (3.3 V regulator), PSU1 IRM-10-5 (AC-DC 5 V module). | VERIFIED | `ch:...GaggiaBoard_V3.sch` parts list |
| L-011 | Pump drive: OK2 MOC3021M optotriac into TR1 Z0107MN triac, snubber R13 (220 R) + C5 (10 nF). Optotriac LED is fed from PA1 through R1 (470 R). | VERIFIED | `.sch` nets `N$39`, `N$8`, `N$9`, `PUMP_P` |
| L-012 | Valve drive: PC13 to R4 (10 k) to a T1/T2 NPN pair to the input LED of K1 (AQH-type AC SSR). K1 switches `AC_P` to J13 pin 1. | VERIFIED | `.sch` nets `PC13`, `N$14`, `N$12`, `N$11`, `N$13`, `3WAY` |
| L-013 | SSR outputs (J9): PA15 and PA8 each go through a 10 k base resistor (R34, R33) into a dual NPN (Q12), which pulls the gates of a dual P-FET (Q11) low. Q11 switches 5 V to J9 pins 2 and 3 (pin 1 is GND). The gates have 120 k pull-ups to 5 V (R31, R32). | VERIFIED | `.sch` nets `N$46`..`N$49`, `N$10`, `N$6` |
| L-014 | The README maps PA15 to SSR1 and PA8 to SSR2. Which of J9 pins 2 and 3 is which was not resolved from the netlist. | VERIFIED (README), UNVERIFIED (pin order) | `ch:...V3/README.md` |
| L-015 | Zero-cross detector: mains through two 220 k resistors (R20, R21) into bridge B1, then (through R15 and transistor Q10) the LED of optocoupler OK1. OK1's output goes to PA0 with a 10 k pull-up (R14) to 3.3 V. The pulse polarity was not worked out from the netlist. | VERIFIED (topology), BENCH (polarity) | `.sch` nets `AC_P`, `AC_N`, `N$36`, `N$37`, `N$44`, `N$45`, `N$7`, `PA0` |
| L-016 | ADC: ADDR tied to GND (address 0x48). AIN1 to AIN3 tied to GND. AIN0 is the pressure input from J6 pin 3, with no divider. VDD is 5 V. | VERIFIED | `.sch` nets `GND`, `PRESSURE`, `5V` |
| L-017 | I2C1 (PB6 SCL, PB7 SDA) has 10 k pull-ups to 3.3 V (R23, R24), a Qwiic connector (J2) on the 3.3 V side, and a TXS0102 translating to the 5 V side where the ADC sits. | VERIFIED | `.sch` nets `I2C1_SCL`, `I2C1_SDA`, `N$22`, `N$38` |
| L-018 | MAX31855: VCC 3.3 V, CS = PA6, SCK = PA5, MISO = PB4. Thermocouple connector J4: pin 1 = T-, pin 2 = T+ (each through a ferrite bead). | VERIFIED | `.sch` nets `SPI1_*`, `PA6`, `N$3`, `N$4`, `N$26`, `N$5` |
| L-019 | Nets that only reach BlackPill pins (spare): PB1, PB5, PB12, PB13, PB14, PA4 (SPI1_NSS), PA7 (SPI1_MOSI), PB10 and PB3 (I2C2). PA11 and PA12 have no net in V3. | VERIFIED | `.sch` nets list |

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

| ID | Fact | Status | Source |
|---|---|---|---|
| L-030 | 5 V comes from PSU1 (IRM-10-5). IC1 (LD117AS33, 800 mA class) makes the 3.3 V rail. The BlackPill's own 3V3 header pins are wired to that same rail. | VERIFIED | `.sch` nets `3V3`, `5V` |
| L-031 | The mains-referenced circuits (zero-cross, pump triac, valve SSR) reach the MCU side through optocouplers (OK1, OK2) or an SSR (K1). The IRM-10-5 is believed to be an isolated module. | VERIFIED (optocouplers), UNVERIFIED (PSU isolation: check the datasheet) | `.sch` parts list |
| L-032 | Heater, steam and valve outputs default to off when their MCU pin floats: PA15, PA8 and PC13 have 3.3 kohm pull-downs (R6, R7, R9) and the P-FET gates are pulled up. PA1 (pump) has no pull-down. | VERIFIED | `.sch` nets `PA15`, `PA8`, `PC13`, `PA1` |

## 3. Legacy Gaggiuino firmware (what the board was designed to run)

| ID | Fact | Status | Source |
|---|---|---|---|
| L-040 | Pins: ZC PA0, dimmer PA1, heater relay PA15, brew PC14, steam PC15, valve PC13, thermocouple SPI PA5/PB4/PA6, HX711 PB0/PB8/PB9, Nextion on USART2, ESP on USART1. These agree with the schematic and with the GaggiMate config for this board (section 8). | VERIFIED | `gg-legacy:src/pindef.h` |
| L-041 | The `SINGLE_BOARD` build instantiates `ADS1015 ADS(0x48)`. Other builds use `ADS1115`. So the V3 board is expected to carry an ADS1015. | VERIFIED | `gg-legacy:src/peripherals/pressure_sensor.cpp:9-13` |
| L-042 | Zero-cross edge is `FALLING`. Pump uses `PSM pump(zcPin, dimmerPin, 100, FALLING, 1, 6)`. | VERIFIED | `gg-legacy:src/peripherals/pump.h:8`, `pump.cpp:8` |
| L-043 | The `main` branch of the Gaggiuino repo holds only `README.md`, `LICENSE`, CI config and a logo. It points to Releases for binaries and to the legacy branch for source. | VERIFIED | `gg-main` tree (12 entries) |
| L-044 | A Hackaday article says the newest Gaggiuino has no public source. Consistent with L-043 but not independently checked. | UNVERIFIED | Search snippet |

## 4. The owner's headless module (unchanged hardware)

| ID | Fact | Status | Source |
|---|---|---|---|
| L-134 | Gaggiuino Gen 3 "headless" is an ESP32 module (official: the E177 PCB, "Headless E177 PCB & cable") that plugs into **J1 in place of the screen** with the same JST-PH cable, serves the web UI over Wi-Fi, and runs `ui-headless.bin` plus `ui-web.bin`. The docs say ESP32 systems "must be enabled by official suppliers" and warn that the blue and yellow wires of pre-made cables may be reversed from the schematics ("verify connection points, not just color"). A third-party loader README (not affiliated with Gaggiuino) says official modules have flash encryption keys burned in and will not boot an unencrypted image, that headless "should work on any ESP32-S3-N16R8 module", and lists the screen UART as **GPIO17 to PA3 and GPIO18 to PA2** (headless is "similar"; no headless pin table). That pairs GPIO17 with the STM32 RX, so 17 is the module's TX (DERIVED). Gaggiuino's ESP32 source is not public (L-043). The STM32 to ESP32 link is nanopb, but its framing and schema were not seen, so compatibility with GaggiMate's protocol (L-102) is assumed absent: both ends must be swapped together. | VERIFIED (doc text, loader README text), UNVERIFIED (flash encryption claim, headless GPIOs, E177 internals), DERIVED (TX/RX roles) | <https://github.com/GAGGIUINO/gaggiuino.github.io> `docs/guides/interface-headless.md`, `guides-stm32/pcb-guide.md`, `guides-stm32/mcu-flashing.md`; <https://github.com/a4vgx7b2M/gaggiuino-esp32-loader> |
| L-135 | The owner's own working Gaggiuino headless build (loader issue #22, Dec 2025, release v.a06f97fd, confirmed working by the owner on 2025-12-27): a generic **ESP32-S3-N16R8 dev board** (two USB-C, 44 pins) plus a separate **micro SD reader without a regulator** (SPI-mode breakout with 10 k resistors), and a JST XH connector "the same as the original Gen2 Nextion screen", so the existing J1 cable is reused. The Cirkit wiring diagram in that issue: cable red to 5Vin, black to GND, **blue to GPIO17, yellow to GPIO18**; SD breakout purple to **GPIO10**, dark blue to **GPIO11**, yellow to **GPIO12**, green to **GPIO13**, red to 3V3, black to GND. The diagram does not label the breakout's pads. The roles used (CS 10, MOSI 11, SCK 12, MISO 13) come from the screen layout the issue cites (ESP32-8048S043) and match two other pages (homeding.github.io panel-8048S043 for CS, espboards.dev CYD-ESP32-8048S043 for MOSI, SCLK, MISO). With Gaggiuino the SD card works, but a shot must last at least 15 s to be saved. This confirms L-134's headless GPIOs 17 and 18 on a generic module. **Firmware change (D-10):** `HeadlessDriver.h` reads its UART and SD pins from `GM_HEADLESS_{UART_TX,UART_RX,SD_D0,SD_CLK,SD_CMD,SD_D3}_PIN`, defaulting to the old 43, 44, 39, 40, 41, 42. New env `display-headless-n16r8` sets TX 17, RX 18, CLK 12, CMD 11, D0 13, D3 10, so the SPI wiring is read through SD_MMC in 1-bit mode (CMD is MOSI, D0 is MISO, D3 is CS held high). Builds on 2026-12-05: `display-headless-n16r8` flash 2,293,613 B (35.0% of the 6,553,600 B app partition), RAM 83,084 B; stock `display-headless-8m` unchanged at 2,283,173 B / 82,652 B, equal to the baseline. Both figures are **without the real web UI** (empty stub bundle, L-136). With the real web UI (T-01, 2026-12-06): `display-headless-n16r8` 3,085,341 B flash (47.1% of the 6,553,600 B app partition), 83,124 B RAM (unchanged; the bundle sits in memory-mapped flash). With the update flags of T-02 (L-145): 3,081,789 B flash (47.0%), 83,124 B RAM. Disassembly of `HeadlessDriver.cpp.o` shows `getUARTConf` returning tx 17 and rx 18, `init` parking GPIO17, and `installSDCard` holding GPIO10 high and calling `setPins(12, 11, 13)`. | VERIFIED (issue text and diagram, builds, disassembly), UNVERIFIED (pad names on the breakout; that 1-bit SD_MMC reads this breakout; that 17 is TX, derived from L-134), BENCH (all behaviour) | <https://github.com/a4vgx7b2M/gaggiuino-esp32-loader/issues/22>, `HeadlessDriver.h`, `platformio.ini` `[env:display-headless-n16r8]` |

## 5. GaggiMate (the firmware being ported)

### 5.1 Architecture and headless mode

| ID | Fact | Status | Source |
|---|---|---|---|
| L-100 | Two separate firmwares: controller (`src/controller`, `lib/GaggiMateController`) on the PCB and display (`src/display`) on the screen unit. Both target ESP32-S3 upstream. | VERIFIED | `gm:platformio.ini:114-125`, `CONTRIBUTING.md` |
| L-101 | The controller drives heater, pump, valve and sensors, and holds the safety logic (thermal runaway shutoff). The display holds UI, Wi-Fi, profiles, web UI, MQTT, HomeKit and shot history. | VERIFIED | `CONTRIBUTING.md`, `src/display/plugins/` listing |
| L-102 | Controller-to-display transport is BLE or a wired UART. The UART link is preferred when both are up. Frames are COBS-framed with CRC-16. The controller can be updated over the UART. | VERIFIED | `gm:lib/NanoPbComm/src/uart/README.md` |
| L-103 | The controller enables the UART with `enableUart(ext4Pin, ext5Pin)`. By the UART README, ext4 is RX and ext5 is TX. | VERIFIED | `gm:lib/GaggiMateController/src/GaggiMateController.cpp:182` |
| L-104 | `display-headless` uses the LilyGo-T-RGB board definition (16 MB flash, octal PSRAM, `default_16MB.csv`), which also fits a generic ESP32-S3 N16R8. Only `display-headless-8m` targets a `seeed_xiao_esp32s3` (8 MB). | VERIFIED | `gm:platformio.ini:100-112`, `boards/LilyGo-T-RGB.json` |
| L-106 | The docs say the web flasher only supports the suggested parts, and other setups need a PlatformIO build flashed over USB. | VERIFIED | `docs.gaggimate.eu/docs/flashing` |
| L-107 | "Headless" means a screenless **display** board, not a controller-only mode. `display-headless` is built with `-DGAGGIMATE_HEADLESS`, which leaves out the panel drivers and the UI. `HeadlessDriver` gives it an SD slot (GPIO 39 to 42) and the UART to the controller (TX 43, RX 44). The web UI is then the interface: the API doc says the web UI hides display settings on headless firmware, and the AP login is printed on serial. Headless builds use their own OTA files (`display-headless-firmware.bin`, `-filesystem.bin`). The controller has no standalone mode: its heater settings come from the display ("Heaters stay off until the display delivers these"), and after `PING_TIMEOUT_SECONDS` = 20 s without pings it stops the outputs. A headless setup is therefore still two boards. Added upstream by PR #1038 "Allow UART comms and SD card for headless", merged 2026-11-12, before the pinned `gm` commit. Not checked: whether it is in a tagged release. | VERIFIED (code, PR metadata via `gh`), DERIVED (web UI as the interface), UNVERIFIED (release status) | `gm:platformio.ini:100-112`, `HeadlessDriver.h:6-31`, `Controller.cpp:197-200,578`, `docs/websocket-api.yaml:137`, `WebUIPlugin.h:21-24`, `GaggiMateController.h:24`, `.cpp:338,437-438,581-583` |
| L-136 | How GaggiMate "headless" works. It is the display firmware compiled with `-DGAGGIMATE_HEADLESS`: the build filter drops `src/display/ui/` and all panel drivers except `HeadlessDriver.cpp`, and drops LVGL, GFX and SensorLib. `Controller::setup()` skips `DefaultUI` and `ui->init()`; everything else is unchanged: LittleFS or SD, profiles, the plugin set (Web UI, MQTT, HomeKit or mDNS, BLE scales, shot history), Wi-Fi. Wi-Fi joins the saved network, else starts an access point at `4.4.4.1` and prints the SSID and password on serial. The web UI is the only interface besides the machine's own switches, which the controller forwards as button states 0 to 3. The status frame sends `hl: true`, so the web UI hides display settings. OTA pulls `display-headless-*.bin`. Link to the controller: UART if the driver reports it (`enableUart(rx, tx)` then `comms.init`), BLE as fallback, UART preferred; COBS plus CRC-16 framing, 250 ms keepalives, protocol version 16, a mismatch blocks control and leaves OTA only. The display pings every 2 s; the controller stops heater, pump and valve if it hears nothing for 20 s, and a latched thermal fault is not cleared by a timeout. Components needed: a controller board with controller firmware, a display-side ESP32-S3 running `display-headless*`, the 4-wire J1 cable (5 V, TX, RX, GND), a built web UI bundle, and a phone or PC on Wi-Fi; an SD card is optional. **Gotcha:** the web UI is embedded from `src/display/webassets/`; without `scripts/build_webui.sh` the pre-build hook writes an empty stub (`web_ui.bin` is 1 byte after a fresh clone; T-01 built the real bundle on 2026-12-06 and it is now 786,236 B in this tree, git-ignored), so a headless firmware built from a fresh clone serves an empty UI until `build_webui.sh` has run. Not run on hardware. | VERIFIED (source reading, builds) | `HeadlessDriver.h/.cpp`; `platformio.ini:100-112`; `Controller.cpp:58-147,198,277-302,491-600`; `Controller.h:22`; `constants.h:5`; `WebSocketHandler.cpp:433`; `WebUIPlugin.h:22`; `GaggiMateController.h:24`, `.cpp:437,581`; `lib/NanoPbComm/src/uart/README.md`; `Protocol.h:28`; `scripts/embed_webui_pre.py` |
| L-138 | Firmware updates from the web UI. The display checks GitHub releases of `jniebuhr/gaggimate` (`RELEASE_URL`) and offers display and controller updates; an update runs only when the user starts it in the web UI. A headless display update downloads `display-headless-firmware.bin`, the stock build with the UART on GPIO43/44 and SD on 39 to 42, not this module's pins. A controller update downloads `board-firmware.bin`, an ESP32 image, and streams it to the controller over the link, where the STM32 build's `Update.h` stand-in refuses it. So on this hardware a display update from the web UI would cut the link until the module is reflashed over USB, and a controller update cannot succeed (R-17). This describes the stock envs; `display-headless-n16r8` has been changed since (T-02, L-145). | VERIFIED (code reading), DERIVED (the effect on this hardware) | `src/display/plugins/WebUIPlugin.h:20-27`, `WebUIPlugin.cpp:45-56,80-90,309`, `ports/stm32/stm32_compat/src/Update.h` |

### 5.2 Board selection

| ID | Fact | Status | Source |
|---|---|---|---|
| L-110 | Each hardware variant is a `ControllerConfig` struct of GPIO numbers and capability flags. | VERIFIED | `gm:lib/GaggiMateController/src/ControllerConfig.h` |
| L-112 | Stock detection: GPIO40 is driven high, GPIO11 is read with `analogReadMilliVolts`, and `boardId = round(mV / 100 - 0.5)`. Three tries, then `ESP.restart()` forever. A board with no matching config reboot-loops. | VERIFIED | `GaggiMateController.h:28-29`, `GaggiMateController.cpp:472-496` |
| L-125 | An unused namespace-scope `const ControllerConfig` still ends up in the binary: it holds a `std::string`, so it has a constructor that runs at boot. Unguarded, a V3 config grew the stock `controller` env from 735,153 B to 735,589 B of flash (+436 B) and from 61,812 B to 62,132 B of RAM (+320 B). Guarded by `#ifdef GAGGIUINO_V3`, stock returns to exactly 735,153 B and 61,812 B. | VERIFIED | Builds of 2026-12-05, `ControllerConfig.h` |
| L-128 | Board selection in the V3 build: `detectBoard()` under `#ifdef GAGGIUINO_V3` sets `_config = GAGGIUINO_V3_CONFIG` (since 2026-12-06 only `GAGGIUINO_V3_STM32`), runs the hardware check (L-129) and returns. The stock loop sits in the `#else` branch, so the ID pins are never touched. Building `-DGAGGIUINO_V3` without `-DGM_PLATFORM_STM32` stops with an `#error`. The stock `controller` binary is unchanged. | VERIFIED (build), BENCH (behaviour) | `GaggiMateController.cpp:477-495`, `ControllerConfig.h:306-351` |
| L-129 | Hardware check in the V3 build (`GaggiuinoV3Check.cpp`, pure logic in `BoardCheck.h`). MAX31855: 3 frames 120 ms apart, reserved bits D3 and D17 zero, fault bit D16 equals OR of D2..D0, not all 0 or all 1, cold junction in -40..125 C and within 1 C across frames. ADC: probe at 0x48, then one single-shot conversion at data-rate code 0 (ADS1015 128 SPS about 7.8 ms, ADS1115 8 SPS about 125 ms); windows 4 to 30 ms and 90 to 250 ms. Failure: 3 tries, log the reason, restart, as stock detection does. Limits: it checks the peripherals, not an identity, and the zero-cross and switches are not checked. Host tests: 18 tests pass, 6 deliberate mutations of the logic each fail tests; 7 of 8 older suites pass (`test_ota_loadtest` needs POSIX sockets, not buildable on Windows). Run with a scratchpad `ziglang` compiler using the native env's flags, not through `pio test`. Part of `env:controller-stm32-blackpill`. Not run on hardware. | VERIFIED (host tests, builds), BENCH (behaviour on the board) | `BoardCheck.h`, `GaggiuinoV3Check.cpp`, `test/test_board_check/` |

### 5.3 Drivers and libraries

| ID | Fact | Status | Source |
|---|---|---|---|
| L-120 | The pressure ADC driver hardcodes `ADS1115(0x48, &Wire1)`, gain index 0 (+/-6.144 V), data rate code 7 (860 SPS), single-shot mode, a 400 kHz I2C clock, a total rate budget of 570 SPS, and 16-bit scaling (`ADC_STEP = 6.144 / 32767`). | VERIFIED | `gm:.../peripherals/ADSAdc.cpp:13-26`, `ADSAdc.h:13-17` |
| L-121 | The library list uses `robtillaart/ADS1X15` (which has both ADS1015 and ADS1115 classes), `robtillaart/MAX31855`, a GaggiMate fork of the PSM library, `NayrodPID`, nanopb and NimBLE. | VERIFIED | `gm:lib/GaggiMateController/library.json` |
| L-122 | Dimmed pump: `_psm(sense_pin, ssr_pin, 100, FALLING, 1, 4)`. Same edge as Gaggiuino (L-042). The last argument differs (4 versus 6). | VERIFIED | `gm:.../peripherals/DimmedPump.cpp:7` |
| L-123 | Thermocouple (MAX31855 over SPI), brew and steam inputs, and the dual-HX711 scale (CLK plus two data lines) exist in GaggiMate with the same shape as on V3. The brew and steam inputs use `INPUT_PULLUP`, which suits the V3's dry contacts with no external pull-ups. | VERIFIED | `ControllerConfig.h`, `peripherals/` listing, `peripherals/DigitalInput.cpp:9` |
| L-124 | GaggiMate's documented pressure transducer is 0 to 1.6 MPa, 5 V supply, 0.5 to 4.5 V output. The transducer on the owner's machine was not checked. The scale is configurable (`PressureSensor::setScale`), so a different range is a setting, not a hardware change. | VERIFIED (GaggiMate), UNVERIFIED (owner's transducer) | `docs.gaggimate.eu/docs/sourcing-pcb`, `PressureSensor.cpp` |
| L-126 | In normal (non dual-boiler) mode `altPin` is a `SimpleRelay` driven by relay-control index 1 from the display. The display sends it only for an active grind process when the "alt relay function" setting is grind (the default). It is switched off in `stopOutputs()` and on ping timeout. So SSR2 on J9 stays off during brew and steam; do not wire a load to it that must not switch with the grinder. | VERIFIED | `GaggiMateController.cpp:100,235,303-325,556,597`; `src/display/core/Controller.cpp:1092-1095,1205-1206`; `Settings.h:641` |
| L-127 | ADS1015 support, checked in `robtillaart/ADS1X15` 0.5.4 (the version in `.pio/libdeps`, pinned by `^0.5.2`). The `ADS1015` class sets `_bitShift = 4`, so `getValue()` returns the 12-bit result and +/-6.144 V full scale is 2047 counts (about 3 mV per count). Data-rate codes 0 to 7 are 128, 250, 490, 920, 1600, 2400, 3300, 3300 SPS (ADS111x: 8, 16, 32, 64, 128, 250, 475, 860). Same address 0x48, same single-shot request path, same `isReady()`. Patched in `ADSAdc.h/.cpp` behind `-DGM_ADC_ADS1015`: `ADC_STEP` 6.144 / 2047, code 3 (920 SPS, about 1.09 ms), `ADC_CONVERSION_WAIT_US` unchanged at 1400. Compiles; not run against a real ADS1015. Side effects: resolution about 0.012 bar per count (was about 0.0005), and `PressureSensor::_adc_floor` truncates 0.5 V to 166 counts (166.6 exact), a worst case of about 0.007 bar of offset. | VERIFIED (library, build), BENCH (behaviour on the chip) | `ADS1X15.cpp:256-289,569-616,678-725`, `README.md:284-293`, `ADSAdc.h:13-35`, `PressureSensor.cpp:8-9` |

### 5.4 Prior art

| ID | Fact | Status | Source |
|---|---|---|---|
| L-132 | Nobody was found who ran GaggiMate on a Gaggiuino board. Closest is upstream issue #119 "Gaggia - GCP Gaggiuino V3 (or lower)" (opened 2025-02-26, closed 2026-01-20). The maintainer replied that "The wiring and connecting components are similar, you can drop in the GaggiMate PCB and Screen", and that he was not sure he should write a conversion guide. The reporter ordered a GaggiMate Pro PCB and a screen and reused the sensors and switch wiring. That swaps the controller board; it does not run GaggiMate on the Gaggiuino board. No Gaggiuino mention on the docs pages read. Not searched: Discord, Reddit, home-barista. | VERIFIED (issue text and dates via `gh`), UNVERIFIED (docs pages, searched through a summarising fetch tool) | <https://github.com/jniebuhr/gaggimate/issues/119> |

## 6. The STM32 port (controller on the BlackPill)

| ID | Fact | Status | Source |
|---|---|---|---|
| L-137 | The controller builds for the STM32F411 BlackPill as `env:controller-stm32-blackpill`: a 12-file shim library under `ports/stm32/` plus small guarded edits; the control code is unchanged. No BLE (`GM_NO_BLE`), so the display link is the J1 UART only; controller OTA is refused (`Update.h` stand-in); `Preferences` is RAM-only, which the V3 config never writes; add-on probing is compiled out. Logs go to USB CDC on the BlackPill's USB-C. Flash and RAM figures are in STM32-PORT.md section 2. Compiled and linked; never run, not even emulated. Run-time risks and review findings: STM32-PORT.md sections 6 and 7. | VERIFIED (build), DERIVED (behaviour) | `platformio.ini` `[env:controller-stm32-blackpill]`, `ports/stm32/`, STM32-PORT.md |
| L-139 | The STM32duino variant behind `board = blackpill_f411ce` assumes the WeAct board: STM32F411CEU6, 512 KB flash, 128 KB RAM, and a **25 MHz crystal** (PLLM 25, PLLN 192), unless the build defines `ARDUINO_BLACKPILL_F411CE_8M` (8 MHz crystal: PLLM 4, PLLN 100). The board file names the "WeAct Studio BlackPill V2.0" and defaults to `stlink` uploads, with `dfu` available; the env now sets `upload_protocol = dfu`. A BlackPill with another chip or crystal would run at wrong clocks (USB and UART baud off) or not fit (R-18). | VERIFIED (installed core source), DERIVED (effect on a clone) | `framework-arduinoststm32/variants/STM32F4xx/F411C(C-E)(U-Y)/variant_BLACKPILL_F411CE.cpp:94-104`, `variant_BLACKPILL_F411CE.h:146-152`, `platforms/ststm32/boards/blackpill_f411ce.json` |
| L-140 | Scale, ToF and LED on this build need no change for a machine without them. The hardware scale is always created from the config's J8 pins and detects itself at boot: if the HX711 data lines never go ready, or fail the GM-249 check (data line released after the 25th clock in at least 4 of 5 warm-up reads, and non-zero data), it logs and disables itself, and the display sees no hardware scale. The ToF distance sensor and the LED controller live on the 4-pin peripheral port, which the V3 config disables (`sunriseSdaPin`, `sunriseSclPin` = 0), and add-on probing is compiled out on the STM32. **Do not set unused pins to 0 without checking the code:** 0 means "unused" only where the code tests `!= 0`, and on the BlackPill digital pin 0 is PA0, the zero-cross input. `HardwareScale` does not test its pins, so its J8 pins must stay as they are. | VERIFIED (code), BENCH (the scale reporting "not detected") | `GaggiMateController.cpp:118-147`, `peripherals/HardwareScale.cpp:45-101`, `variant_BLACKPILL_F411CE.cpp:17-18` |
| L-141 | Weight-target (volumetric) shots and the predictive stop. A weight source is needed: release builds accept a Bluetooth scale paired with the display or a hardware scale (`isVolumetricAvailable`). The stop is predictive: a linear fit over the last 4 s of weight projects what will still drip during the learned brew delay (clamped to 8 g), stops early by that much, and adjusts the delay after each shot. Builds with `-DNIGHTLY_BUILD` add a virtual scale: the controller's pump flow estimate counts as a weight source whenever the controller can dim the pump, which this board can. The estimate is `DimmedPump::getCoffeeVolume()` (the pressure controller's coffee output estimate), which the controller sends only while the valve is open and only on boards with pressure and dimming, the STM32 build included; no controller change is needed. With the flag, a scale that stops reporting mid-shot also hands over to the estimate. In this tree `NIGHTLY_BUILD` gates nothing but the virtual scale (six blocks in `Controller.cpp/.h`). Upstream sets it only in its nightly CI. **`env:display-headless-n16r8` sets it since 2026-12-06 (D-12, T-08):** 2,294,425 B flash, 83,124 B RAM (+812 B, +40 B over the build without it), and the binary contains the hand-over log text. Bluetooth scales pair with the headless module's own radio, so the STM32's lack of BLE does not matter (library `gaggimate/esp-arduino-ble-scales` v1.0.7). How accurate the flow estimate is on this machine is unknown. | VERIFIED (code, build), UNVERIFIED (accuracy) | `src/display/core/Controller.cpp:395-399,807-813,1340-1352,1466-1522,1587-1595`, `GaggiMateController.cpp:643-654`, `peripherals/DimmedPump.cpp:49`, `Controller.h:358-368`, `process/BrewProcess.h:66-80`, `process/Process.h:4`, `platformio.ini` `lib_deps`, `.github/workflows/build-nightly.yml:57,83,103` |
| L-142 | How the STM32 build's fault paths ended before T-04, all with every output left at its last level. (1) STM32duino FreeRTOS 10.3.3 defines `HardFault_Handler`, `BusFault_Handler` and `UsageFault_Handler` as **strong** symbols that blink `LED_BUILTIN` (`errorBlink`: `noInterrupts`, `pinMode`, `digitalWrite`, a nop delay), and the library is linked as objects (`libArchive: false`), so a second definition does not link. (2) `MemManage_Handler` and `NMI_Handler` are weak aliases of the startup file's `Default_Handler` loop; so is every unused interrupt vector. (3) The PlatformIO STM32 builder defines `NDEBUG`, so the core's `Error_Handler()` and `_Error_Handler()` are inline `while (1)` macros, defined only if not defined yet; the core reaches the HAL config's optional `hal_conf_extra.h` first. The variant's `SystemClock_Config` calls `Error_Handler()` before `setup()`. (4) `FreeRTOSConfig_Default.h` sets `configASSERT` to mask interrupts and spin, and `configCHECK_FOR_STACK_OVERFLOW` and `configUSE_MALLOC_FAILED_HOOK` to 0, all three without `#ifndef`; the library reads `STM32FreeRTOSConfig.h` instead of that file when one is on the include path. (5) The heap is newlib's (`heap_useNewlib_ST.c`), whose `_sbrk` calls the malloc-failed hook when enabled. (6) The core's `_exit()`, where `abort()` ends, is a weak loop. (7) The core's port table `GPIOPort_list` is in RAM; `digitalPin[]` and `analogInputPin[]` are `const`. | VERIFIED (installed source) | `STM32duino FreeRTOS/src/STM32FreeRTOS.c:26,113,122,131`, `library.json:13`, `src/FreeRTOSConfig.h:11-17`, `src/FreeRTOSConfig_Default.h:132,134,220`, `portable/MemMang/heap_useNewlib_ST.c:172-190`; `framework-arduinoststm32/tools/platformio/platformio-build.py:252`, `libraries/SrcWrapper/inc/stm32_def.h:262-276`, `system/STM32F4xx/stm32f4xx_hal_conf.h:7-13`, `variants/.../variant_BLACKPILL_F411CE.cpp:108,120`, `libraries/SrcWrapper/src/syscalls.c:131`, `libraries/SrcWrapper/src/stm32/PortNames.c:32`; CMSIS `startup_stm32f411xe.s:112,242-248` |
| L-143 | Since T-04 (2026-12-06) every path in L-142 except unused interrupt vectors ends in `gm_failsafe_stop()` (`src/controller/stm32_failsafe.cpp`): interrupts masked (`cpsid i`), then for each of heater PA15, SSR2 PA8, pump PA1 and valve PC13 the port clock enabled, `BSRR` set to the off level, push-pull, output mode, from `GAGGIUINO_V3_OUTPUTS` (`GaggiuinoV3Outputs.h`, the same constants the config uses) and the core's `const` pin table; then a spin that rewrites them and never reloads the watchdog. Checked in the build: the vector table's NMI, HardFault, MemManage, BusFault and UsageFault entries point into `stm32_failsafe.cpp.o`, whose handlers reset MSP to `_estack` (0x20020000) before calling the stop; the library's three handlers and `errorBlink` are in the discarded sections; the core's weak `_exit` is discarded; 69 call sites reach the stop (FreeRTOS kernel asserts, the controller's own `configASSERT` in `setup()`, `SystemClock_Config`, `USBD_LL_Init`, `HardwareTimer`, `Uart::begin`, `TwoWire` buffer allocation, `pinMode`, `__malloc_lock`); `vTaskSwitchContext` calls the stack-overflow hook and `_sbrk_r` the malloc hook. Flash 153,404 B (-456 B), RAM 23,172 B (+8 B). Not run on the chip. | VERIFIED (map, disassembly), BENCH (behaviour) | `.pio/build/controller-stm32-blackpill/firmware.map`, `arm-none-eabi-objdump -d firmware.elf`, STM32-PORT.md section 7 finding 3 |
| L-144 | The real web UI builds on this machine (T-01, 2026-12-06). `scripts/build_webui.sh` ran unchanged from Git Bash: `npm ci` then `npm run build` (Vite) in `web/`, gzip of the `.js`, `.css` and `.html` assets, then `python3 scripts/embed_webui.py` (here `python3` is a working Python 3.13.14, so no edit was needed). Node v26.13.1 and npm 11.20.0 were used although `.nvmrc` asks for `lts/krypton`; the build succeeded, so no fallback was needed (npm printed deprecation warnings and a `sharp` install-script notice only). Output in the git-ignored `src/display/webassets/`: `web_ui.bin` 786,236 B (104 assets), `web_ui_manifest.h` 7,933 B. Rebuilding `display-headless-n16r8` with it gives flash 3,085,341 B (47.1% of the app partition, +790,916 B over the stub build), RAM 83,124 B (unchanged). The bundle is the stock upstream web app: it was not changed. The update check lives in the firmware, not the bundle (L-145). Not served from a running module. | VERIFIED (script run, build output, file sizes), BENCH (that the module serves it) | `scripts/build_webui.sh`, `scripts/embed_webui.py`, `.pio/build/display-headless-n16r8/` |
| L-145 | The module's web UI update path now follows the fork and offers no controller update (T-02, 2026-12-06), in `display-headless-n16r8` only. **Flags** (defaults are today's values, so stock envs are unchanged): `GM_OTA_RELEASE_URL` (default `https://github.com/jniebuhr/gaggimate/releases/`), `GM_OTA_DISPLAY_FIRMWARE` and `GM_OTA_DISPLAY_FILESYSTEM` (defaults `display-headless-firmware.bin` and `display-headless-filesystem.bin`, or the `display-*` names without `GAGGIMATE_HEADLESS`), read in `WebUIPlugin.h`; `GM_OTA_NO_CONTROLLER_UPDATE`, read in `GitHubOTA.h` as `OTA_CONTROLLER_UPDATES_ENABLED`. The env sets the fork URL (`https://github.com/pvyleta/gaggimate/releases/`, owner from `git remote get-url origin`), the asset `display-headless-n16r8-firmware.bin` and the no-controller flag; `-DNIGHTLY_BUILD` stays (virtual scale, D-12). **Where the controller path is shut** (all in the display firmware; nothing in the controller changed): `GitHubOTA::checkForUpdates()` never sets `_controller_update_required` (`GitHubOTA.cpp:60,76`, also `setControllerVersion` :216), so the status field `controllerUpdateAvailable`, the provider behind the web UI's update badge and the `ota:update:status` event are all false; `isUpdateAvailable(true)` returns false (:84); `GitHubOTA::update()` skips its controller block whatever it is asked (:107), so a request for both components flashes the display only; `WebUIPlugin::loop()` passes `controller=false` to `update()` (`WebUIPlugin.cpp:86`); `handleOTAStart()` drops a request whose `cp` is `controller` before it sets `updating` (:309-316), so no phase or progress event fires either. The only caller of `GitHubOTA::update()` is `WebUIPlugin::loop()` and the only entry is the `req:ota-start` WebSocket message, so there is no other route. **Builds (2026-12-06):** `display-headless-n16r8` 3,081,789 B flash (47.0% of the app partition) / 83,124 B RAM, from 3,085,341 B / 83,124 B before (3,552 B less, probably the controller-update code dropped by the linker; not checked); `display-headless-8m` 3,074,077 B / 82,652 B before and after, `firmware.bin` 3,074,704 B before and after (it carries the real web UI since T-01; the 2,283,173 B in older notes is the stub build); stock `controller` 735,153 B / 61,812 B and `controller-stm32-blackpill` 153,404 B / 23,172 B, unchanged. **In the n16r8 `firmware.bin`** (`grep -a -o`; no `strings` on this machine): `https://github.com/pvyleta/gaggimate/releases/` once, `display-headless-n16r8-firmware.bin` once, no `jniebuhr` string and no "Controller update is required" log string; the 8m image still has the upstream URL and that log string. **Not covered:** nothing ran on hardware or against a live release. The fork has no release yet, so the check finds no `tag/vX.Y.Z` redirect and offers nothing (T-03). Version stamps and the proposed tag scheme are in RELEASES.md. | VERIFIED (code reading, builds, strings in the images), BENCH (run-time behaviour, a real update) | `platformio.ini` `[env:display-headless-n16r8]`, `src/display/plugins/WebUIPlugin.h:20-44`, `WebUIPlugin.cpp`, `lib/OTA/src/GitHubOTA.{h,cpp}`, `RELEASES.md` |
| L-146 | A fork release is published by hand with `scripts/release_fork.sh <tag>` (T-03, 2026-12-06; steps in RELEASES.md section 4). It stages `display-headless-n16r8-firmware.bin` (the module's OTA asset, L-145) and `controller-stm32-blackpill-firmware.bin` (DFU only) and runs `gh release create <tag> --repo <origin's owner/repo> --verify-tag --latest`; it publishes nothing under `--dry-run`, refuses origin = `jniebuhr/gaggimate`, never overwrites a release, and a real run needs a terminal and the tag typed back. It refuses unless the tag is `v2.<minor>.<patch>`, on HEAD and on origin, the tracked tree is clean, `git describe --tags --dirty --match 'v*'` equals the tag, the display image holds the tag as a whole C string, the fork's release URL and the asset name and no `jniebuhr/gaggimate/releases`, `web_ui.bin` is more than the 1-byte stub, is older than the image and its size equals the `web_ui_blob.S.o` contribution in the link map, and the STM32 file is under 512 KiB with a Cortex-M vector table. **Dry run at HEAD `765382d`, no tag:** 5 checks fail and nothing is staged; with `--dry-run --ignore-tag-state` the rest pass (display image 3,082,416 B, controller image 153,928 B, web UI 786,236 B embedded) and the `gh` command is printed. Synthetic images were refused for an upstream URL, a non-Cortex-M controller file, a `v2.0.0-1-g...` stamp and the 1-byte stub. `--build --skip-web` ran the PlatformIO build (up to date, same sizes). **Not covered:** a real publish; a build from a tagged commit (so that the image stamps the bare tag is untested; `git describe` on a tagged clean HEAD prints the tag by definition); `--build` with the web UI step; whether a pushed `v*` tag starts upstream's `build.yml` on the fork and fails at its upload step (Actions are enabled on the fork, no runs yet; read from the files, T-16). | VERIFIED (dry run, synthetic refusals, the PlatformIO build), UNVERIFIED (real publish, tagged build, the fork's workflow runs) | `scripts/release_fork.sh`, `RELEASES.md` section 4, `.github/workflows/build.yml`, `.github/actions/upload-firmware/action.yml` |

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

| ID | Risk | Severity | Mitigation | Status |
|---|---|---|---|---|
| R-02 | ADC mismatch: the board is expected to carry an ADS1015 (L-041), stock GaggiMate expects an ADS1115 (L-120). | High | Firmware patch (D-07, L-127); the STM32 env builds for the ADS1015. If U4 reads ADS1115, drop `-DGM_ADC_ADS1015` from that env. | Firmware done. Open: U4 not read (Q-01), never run on a chip. |
| R-03 | I2C timing: 10 k pull-ups and a TXS0102 on the path (L-017) against GaggiMate's 400 kHz and 500 SPS schedule. | Medium | Watch for ADC errors in the log. Lower `adcRates` in the config or the I2C clock if the bus is marginal (both software). | BENCH |
| R-04 | Pump dimming on the wrong zero-cross timing could chop the pump badly or fire the triac at the wrong phase. | Medium | The last PSM constructor argument is 6 in Gaggiuino and 4 in GaggiMate: start there and tune. Optional: capture PA0 on a logic analyser (MAINS rules, PLAN section 3). | BENCH |
| R-05 | Board detect: no config match means an endless reboot (L-112). | Medium | Done in firmware (D-08, L-128): fixed config plus a hardware check (L-129). A wrong or miswired board ends in a logged restart loop. On the STM32, `main.cpp` drives the four outputs low before anything else. | Done in firmware, not run |
| R-07 | Boot-time pin states: after reset the STM32 pins float until the firmware sets them (PA15 is JTDI with a pull-up). PA15, PA8 and PC13 have pull-downs on the board, PA1 (pump) has none (L-032), and the driver stages were not analysed. The same window exists under Gaggiuino. | Medium | `setup()` drives heater, SSR2, pump and valve low first (STM32-PORT.md). A fault or a clock that fails to start before `setup()` now also drives them off (T-04, L-143). Bring-up is done with mains unplugged, so nothing can switch a load. | Firmware part done, BENCH |
| R-08 | Mains safety: the board carries mains. A firmware fault could leave the heater on. | High | Keep GaggiMate's thermal-runaway and link-loss logic unmodified. All bring-up with mains unplugged. First mains runs attended. Probing the board with mains on needs an isolation transformer and RCD. Keep the machine's independent thermal cutout. | Standing |
| R-09 | Licence: GaggiMate firmware is CC BY-NC-SA 4.0. Distributing a derivative must stay non-commercial and share-alike. The fork is public. | Low | Personal use is fine. | Info |
| R-10 | The Eagle V3 file is marked WIP and the real board may differ (L-004). | Low | The pin map agrees with the legacy Gaggiuino firmware (L-040), and the board runs Gaggiuino today. The current closed Gaggiuino firmware's pins were not seen. Bring-up checks each input and output. | BENCH |
| R-16 | STM32 port run-time behaviour is unproven: ADC scheduling on a 16-bit timer, task stack sizes copied from the ESP32, a 1 KB interrupt stack, several tasks writing USB CDC, and a watchdog that only proves the loop task runs (STM32-PORT.md sections 6 and 7). | High | Fault paths done in firmware (T-04, 2026-12-06): every fault, `Error_Handler`, failed `configASSERT`, stack overflow (now checked), failed allocation and `abort()` drives the four outputs off and stops (L-143); unused interrupt vectors still spin in `Default_Handler` until the watchdog resets the chip. Still owed before mains: a watchdog that checks the control tasks (T-05, PLAN phase 2). Measure stacks and ADC timing on the bench (PLAN phase 4). | Open. Fault paths done, not run |
| R-17 | A firmware update started from the web UI breaks the drop-in: the display would flash the stock headless image (wrong UART and SD pins for this module, link lost), and a controller update cannot install on the STM32 (L-138). | Medium | Fixed in firmware by T-02 (L-145): the n16r8 build follows the fork's releases, downloads `display-headless-n16r8-firmware.bin` and never offers, reports or attempts a controller update. The fork has no release yet, so nothing is offered; `scripts/release_fork.sh` (T-03, L-146) can publish one once the owner tags it. Until a release exists and the owner has tried an update with the controller link unplugged, keep flashing both boards over USB. | Fixed in firmware (built, not run); the release script exists (dry-run checked), waiting for the owner to publish (Q-15) |
| R-18 | The env assumes the WeAct board: STM32F411CEU6 and a 25 MHz crystal (L-139). The owner's BlackPill is an STM32F411 from the official Gaggiuino distribution (L-003), so a match is likely; the crystal was not read. | Low | If USB does not enumerate or the link baud is off at bring-up, read the crystal. An 8 MHz crystal needs `-DARDUINO_BLACKPILL_F411CE_8M` (untested). | Low, owner statement |
| R-19 | The SD breakout is wired for SPI mode and read through SD_MMC in 1-bit mode (L-135). That may not work. | Low | If it fails, GaggiMate keeps shot history on internal flash. Reading the card in SPI mode would be a software change. | BENCH |
| R-20 | The UART roles on the module (GPIO17 = TX) are derived, not read (L-134). | Low | If the link does not come up on UART, swap `GM_HEADLESS_UART_TX_PIN` and `_RX_PIN` in the env. | BENCH |
| R-21 | Rollback depends on the Gaggiuino files and on the module's loader. The loader README warns about flash encryption on official modules (L-134); the owner's module is not official. | Medium | Before the first GaggiMate flash: back up the module's full flash with esptool, keep the exact Gaggiuino STM32 and ESP32 files in use now (Q-13). | Open |

## 10. Decision log

| ID | Date | Decision | By | State |
|---|---|---|---|---|
| D-01 | 2026-12-05 | Target board: the owner's socketed-BlackPill Gaggiuino PCB v3. | Owner | Decided |
| D-06 | 2026-12-05 | Fork of `jniebuhr/gaggimate` under the owner's GitHub account (public), shallow clone, `upstream` remote kept. Docs at the repo root. The first working branch was `gaggiuino-v3-port`; the active branch is now `stm32-blackpill-spike` (HANDOVER section 2). | Owner (asked), Assistant (did) | Done |
| D-07 | 2026-12-05 | ADC: patch `ADSAdc` for the ADS1015 (behind `-DGM_ADC_ADS1015`) instead of replacing U4. The default ADS1115 path stays untouched. | Owner (chose), Assistant (did) | Implemented, builds |
| D-08 | 2026-12-05 | Board detection: skip it when built with `-DGAGGIUINO_V3` and use the fixed config, after a hardware check (L-129). First written for the ESP32 adapter; the STM32 build uses the same code. | Owner (chose), Assistant (did) | Implemented, builds |
| D-10 | 2026-12-05 | Display: the owner's generic ESP32-S3-WROOM-1 N16R8 module, already wired for Gaggiuino headless. Reuse that wiring: `env:display-headless-n16r8` sets the UART to GPIO17 (TX) and GPIO18 (RX) and the SD pins to 10 to 13, and `HeadlessDriver.h` reads them from `GM_HEADLESS_*_PIN` flags whose defaults leave the stock envs unchanged. | Owner (asked), Assistant (did) | Implemented, builds (L-135). Not run on hardware. |
| D-11 | 2026-12-06 | **Goal: a drop-in software swap on unchanged hardware.** The official PCB v3, its BlackPill (from the official Gaggiuino distribution) and the (unofficial) headless ESP32-S3 N16R8 module stay as they are, with no cable changes. The controller runs on the BlackPill through the STM32 port (reverses the earlier rejection of an STM32 port, old D-04); the display is the headless module. The ESP32 adapter and RedPill route and the touch display are shelved (SHELVED.md). Upstreaming is not planned. Done the same day: the ESP32 adapter config and its two envs removed from this branch (kept on `shelved/redpill-adapter`), `ADAPTER.md` removed, `STM32-SPIKE.md` renamed to `STM32-PORT.md`, the STM32 env set to upload over DFU. | Owner (decided), Assistant (did the cleanup) | Decided |
| D-12 | 2026-12-06 | Weight targets without a scale: enable upstream's virtual scale (the pump flow estimate) in `env:display-headless-n16r8` with `-DNIGHTLY_BUILD`, since that flag gates nothing else here. Re-check `grep -rn NIGHTLY_BUILD src lib` after every rebase on upstream. | Owner (asked), Assistant (did, T-08) | Implemented, builds. Accuracy untested. |

## 11. Open questions

| ID | Question | Why it matters |
|---|---|---|
| Q-01 | Which ADC chip is on U4 (read the marking)? ADS1015 keeps `-DGM_ADC_ADS1015` in the STM32 env; ADS1115 means dropping it. | R-02. |
| Q-02 | ~~Is a scale fitted on J8?~~ No hardware scale, no ToF, no LED controller (owner, 2026-12-06). Nothing to change in the build (L-140). | Bring-up checks. |
| Q-05 | Is anything wired to J9 SSR2 that must not switch with a grind process (L-126)? | GaggiMate drives SSR2 as the grinder relay. |
| Q-06 | Is the IRM-10-5 an isolated module (datasheet)? | Safety when a PC is on USB while mains is on (logs during mains tests). |
| Q-09 | ~~Which GPIOs does the module wire to its SD slot?~~ Answered (L-135). Still a bench check: that 1-bit SD_MMC reads the SPI breakout (R-19). | `env:display-headless-n16r8`. |
| Q-10 | ~~What are the BlackPill's chip and crystal?~~ STM32F411 BlackPill from the official Gaggiuino distribution (owner, 2026-12-06). The crystal was not read; it only matters if USB or the UART misbehave (R-18). | L-139. |
| Q-11 | What range is the machine's pressure transducer (as set in Gaggiuino)? | Set the same range in GaggiMate (L-124). |
| Q-12 | Are the BlackPill's USB-C port and its BOOT0 and NRST buttons reachable with the board installed? | Flashing over DFU and reading logs without taking anything apart. If not, the BlackPill comes out of its socket for flashing, which is still no cable change. |
| Q-13 | Which Gaggiuino files are on the machine now (STM32 release, headless loader and UI images), and are copies kept? | Rollback (R-21). |
| Q-14 | ~~Weight-target shots without a scale, from the pump flow estimate?~~ Yes (owner, 2026-12-06): enabled (D-12). Its accuracy on this machine is a T-14 check. | L-141. |
| Q-15 | Which tag should the fork's first release carry? Proposal: `v2.0.0` (scheme in RELEASES.md: `v2.<minor>.<patch>`, above upstream's `v1.10.0`, no suffix). Nothing is tagged or pushed. | The version the module compares against (L-145), and the first release `scripts/release_fork.sh` publishes (L-146, RELEASES.md section 4). Owner's call; the script refuses until the tag exists and is pushed. |

## 12. Negative results and dead ends

- No Gaggiuino to GaggiMate conversion guide exists in the places checked, and nobody was
  found running GaggiMate on a Gaggiuino board (L-132).
- The official Gaggiuino hardware pages were not found by search. The CoffeeHat repo (by the
  author of the V3 board) is the authoritative hardware source.
- A full-history clone of the GaggiMate repo is about 955 MB (GitHub API `size` of
  978,447 KB) and was too slow here. The current tree is about 19 MB.
- Search snippets conflicted about whether "v3" means a socketed or onboard MCU. The
  schematic settles it for the V3 Eagle file; the owner confirmed their board is socketed.
