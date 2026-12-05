# LEDGER: GaggiMate on the Gaggiuino PCB v3

Evidence, decisions and open risks for porting GaggiMate onto the Gaggiuino
GaggiaBoard V3 hardware. Companion files: [PLAN.md](PLAN.md) (what to do) and
[HANDOVER.md](HANDOVER.md) (where things stand, how to continue).

As of: 2026-12-05. Branch: `gaggiuino-v3-port`. Nothing in this file has been
tested on real hardware. The firmware builds are recorded in L-113 and L-125.

## How to read this ledger

Every claim carries a status:

| Status | Meaning |
|---|---|
| **VERIFIED** | Read directly from a primary source (file at a pinned commit) during this research. |
| **DERIVED** | Computed or inferred from VERIFIED facts. The reasoning is stated. Re-check before relying on it. |
| **UNVERIFIED** | Came from a web-search snippet, memory, or a guess. Treat as a lead only. |
| **BENCH** | Can only be settled with the physical board, a multimeter or a logic analyser. |

Source paths are `repo:path@sha7`. Pinned commits are in the next section.

## 1. Pinned sources

| Short name | Repo and ref | SHA | Licence | Used for |
|---|---|---|---|---|
| `gm` | `jniebuhr/gaggimate` @ `master` | `459b16f` (2026-11-23) | CC BY-NC-SA 4.0 (stated in `README.md`; GitHub API reports none) | Firmware, pin tables, display drivers |
| `ch` | `banoz/CoffeeHat` @ `HEAD` | `47d08f2` (2025-10-02) | CC0-1.0 (GitHub API) | GaggiaBoard V3 README and Eagle schematic |
| `gg-legacy` | `Zer0-bit/gaggiuino` @ `release/stm32-blackpill` | `bddc57a` (2024-09-28) | Not read on this branch (it has a `LICENSE` file; the `main` one is CC BY-NC 4.0) | Legacy STM32 firmware: pins, ADC class, zero-cross edge |
| `gg-main` | `Zer0-bit/gaggiuino` @ `main` | `6d5594e` (2025-04-18) | CC BY-NC 4.0 (`LICENSE`) | Confirms what the main branch contains |

Web pages (`docs.gaggimate.eu`, Waveshare, ESPHome) were read on 2026-12-05 and
are not pinned. Search-engine snippets are marked UNVERIFIED throughout.

Not read: `gaggimate/parts` (GaggiMate's hardware files, referenced from
`gm:README.md`), the GaggiaBoard V3.1 and V4 schematics, the official Gaggiuino
documentation site, and any Waveshare or Guition datasheet.

## 2. Gaggiuino GaggiaBoard V3 (the hardware being reused)

### 2.1 Identity and revision

| ID | Fact | Status | Source |
|---|---|---|---|
| L-001 | The V3 schematic has a `BLACKPILL` part (U1) in a socket, not an onboard STM32. The PCBWay listing also asks for two 1x20 2.54 mm female headers for U1. | VERIFIED (schematic), UNVERIFIED (PCBWay) | `ch:Hardware/GaggiaBoard_V3/EAGLE/GaggiaBoard_V3.sch` |
| L-002 | Community listings say PCB v3.1 and v4 have the STM32 soldered on and are not drop-in with v3. The V4 README mentions USB-C (J15) and SWD (J27). | UNVERIFIED (listings), VERIFIED (V4 README) | `ch:Hardware/GaggiaBoard_V4/README.md` |
| L-003 | The owner confirmed (2026-12-05) their board is the socketed-BlackPill v3. | VERIFIED (user statement) | Conversation |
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
| J1 (JST, 4 pin) | 1 = 5 V, 2 = UART2_RX (PA3), 3 = UART2_TX (PA2), 4 = GND. Intended for the Nextion. | VERIFIED |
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
`P2` the other. The numbers match the usual WeAct BlackPill pinout. The
physical socket spacing was not measured.

| Header | Pins 1 to 20 |
|---|---|
| P1 | 1 PB12, 2 PB13, 3 PB14, 4 PB15, 5 PA8, 6 PA9, 7 PA10, 8 PA11, 9 PA12, 10 PA15, 11 PB3, 12 PB4, 13 PB5, 14 PB6, 15 PB7, 16 PB8, 17 PB9, 18 5V, 19 GND, 20 3V3 |
| P2 | 1 5V, 2 GND, 3 3V3, 4 PB10, 5 PB2, 6 PB1, 7 PB0, 8 PA7, 9 PA6, 10 PA5, 11 PA4, 12 PA3, 13 PA2, 14 PA1, 15 PA0, 16 NRST, 17 PC15, 18 PC14, 19 PC13, 20 VB |

Status: VERIFIED against the schematic. BENCH check against the physical board
is still required.

### 2.5 Power and isolation

| ID | Fact | Status | Source |
|---|---|---|---|
| L-030 | 5 V comes from PSU1 (IRM-10-5). IC1 (LD117AS33, 800 mA class) makes the 3.3 V rail. The BlackPill's own 3V3 header pins are wired to that same rail. | VERIFIED | `.sch` nets `3V3`, `5V` |
| L-031 | The mains-referenced circuits (zero-cross, pump triac, valve SSR) reach the MCU side through optocouplers (OK1, OK2) or an SSR (K1). The IRM-10-5 is believed to be an isolated module. | VERIFIED (optocouplers), UNVERIFIED (PSU isolation: check the datasheet) | `.sch` parts list |
| L-032 | Heater, steam and valve outputs default to off when their MCU pin floats: PA15, PA8 and PC13 have 3.3 kohm pull-downs (R6, R7, R9) and the P-FET gates are pulled up. PA1 (pump) has no pull-down. | VERIFIED | `.sch` nets `PA15`, `PA8`, `PC13`, `PA1` |

## 3. Legacy Gaggiuino firmware (what the board was designed to run)

| ID | Fact | Status | Source |
|---|---|---|---|
| L-040 | Pins: ZC PA0, dimmer PA1, heater relay PA15, brew PC14, steam PC15, valve PC13, thermocouple SPI PA5/PB4/PA6, HX711 PB0/PB8/PB9, Nextion on USART2, ESP on USART1. | VERIFIED | `gg-legacy:src/pindef.h` |
| L-041 | The `SINGLE_BOARD` build instantiates `ADS1015 ADS(0x48)`. Other builds use `ADS1115`. So the V3 board is expected to carry an ADS1015. | VERIFIED | `gg-legacy:src/peripherals/pressure_sensor.cpp:9-13` |
| L-042 | Zero-cross edge is `FALLING`. Pump uses `PSM pump(zcPin, dimmerPin, 100, FALLING, 1, 6)`. | VERIFIED | `gg-legacy:src/peripherals/pump.h:8`, `pump.cpp:8` |
| L-043 | The `main` branch of the Gaggiuino repo holds only `README.md`, `LICENSE`, CI config and a logo. It points to Releases for binaries and to the legacy branch for source. | VERIFIED | `gg-main` tree (12 entries) |
| L-044 | A Hackaday article says the newest Gaggiuino has no public source. Consistent with L-043 but not independently checked. | UNVERIFIED | Search snippet |

## 4. GaggiMate (the firmware being ported)

### 4.1 Architecture

| ID | Fact | Status | Source |
|---|---|---|---|
| L-100 | Two separate firmwares: controller (`src/controller`, `lib/GaggiMateController`) on the PCB and display (`src/display`) on the screen unit. Both target ESP32-S3. | VERIFIED | `gm:platformio.ini:114-125`, `CONTRIBUTING.md` |
| L-101 | The controller drives heater, pump, valve and sensors, and holds the safety logic (thermal runaway shutoff). The display holds UI, Wi-Fi, profiles, web UI, MQTT, HomeKit and shot history. | VERIFIED | `CONTRIBUTING.md`, `src/display/plugins/` listing |
| L-102 | Controller-to-display transport is BLE or a wired UART. The UART link is preferred when both are up. Frames are COBS-framed with CRC-16. The controller can be updated over the UART. | VERIFIED | `gm:lib/NanoPbComm/src/uart/README.md` |
| L-103 | The controller enables the UART with `enableUart(ext4Pin, ext5Pin)`. By the UART README, ext4 is RX and ext5 is TX. | VERIFIED | `gm:lib/GaggiMateController/src/GaggiMateController.cpp:182` |
| L-104 | `display-headless` builds the display firmware without UI for a `seeed_xiao_esp32s3`. | VERIFIED | `gm:platformio.ini:100-112` |
| L-105 | The controller board definition is ESP32-S3, `qio_opi` memory, 8 MB flash. That matches an ESP32-S3 N8R8 module, which the docs name. | VERIFIED | `gm:boards/Gaggimate-Controller.json`, docs sourcing and flashing pages |
| L-106 | The docs say the web flasher only supports the suggested parts, and other setups need a PlatformIO build flashed over USB. | VERIFIED | `docs.gaggimate.eu/docs/flashing` |
| L-107 | "Headless" means a screenless **display** board, not a controller-only mode. `display-headless` is built with `-DGAGGIMATE_HEADLESS`, which leaves out the panel drivers and the UI. `HeadlessDriver` gives it an SD slot (GPIO 39 to 42) and the UART to the controller (TX 43, RX 44). The web UI is then the interface: the API doc says the web UI hides display settings on headless firmware, and the AP login is printed on serial. Headless builds use their own OTA files (`display-headless-firmware.bin`, `-filesystem.bin`). The controller has no standalone mode: its heater settings come from the display ("Heaters stay off until the display delivers these"), and after `PING_TIMEOUT_SECONDS` = 20 s without pings it stops the outputs. A headless setup is therefore still two ESP32-S3 boards (this is PLAN phase 5). Added upstream by PR #1038 "Allow UART comms and SD card for headless", merged 2026-11-12, before the pinned `gm` commit; its body is only an auto-generated summary. The upstream README does not mention headless mode and no docs page read explains it (the docs landing page lists "Headless mode" in its feature table, but the check marks are images, so the columns are unclear). Not checked: whether it is in a tagged release. | VERIFIED (code, PR metadata via `gh`), DERIVED (web UI as the interface), UNVERIFIED (docs table columns, release status) | `gm:platformio.ini:100-112`, `HeadlessDriver.h:6-31`, `Controller.cpp:197-200,578`, `docs/websocket-api.yaml:137`, `WebUIPlugin.h:21-24`, `GaggiMateController.h:24`, `.cpp:338,437-438,581-583`, `docs.gaggimate.eu` landing page |

### 4.2 Board selection

| ID | Fact | Status | Source |
|---|---|---|---|
| L-110 | Each hardware variant is a `ControllerConfig` struct of GPIO numbers and capability flags. | VERIFIED | `gm:lib/GaggiMateController/src/ControllerConfig.h` |
| L-111 | IDs in use: 0 Standard 1.x, 1 Standard 2.x, 2 Pro 1.0, 3 Pro Lego, 4 Pro 1.1, 5 Max 1.x, 6 Standard 3.x. ID 7 and up are free. | VERIFIED | `ControllerConfig.h:75-266` |
| L-112 | Detection: GPIO40 is driven high, GPIO11 is read with `analogReadMilliVolts`, and `boardId = round(mV / 100 - 0.5)`. That means ID 4 covers 400 to 499 mV. Three tries, then `ESP.restart()` forever. A board with no matching config reboot-loops. | VERIFIED | `GaggiMateController.h:28-29`, `GaggiMateController.cpp:472-496` |
| L-113 | `registerBoardConfig(ControllerConfig)` exists and appends to the list, and `src/controller/main.cpp` only calls `controller.setup()`, so a call added before `setup()` registers a custom board. It was used briefly for the V3 config, then dropped when the owner chose to skip detection (D-08, L-128). `main.cpp` is stock again; the method stays available. | VERIFIED | `GaggiMateController.h:37`, `.cpp:470`, `src/controller/main.cpp` |

### 4.3 The Pro Rev 1.1 pin set (the target for the adapter)

From `gm:ControllerConfig.h:200-233` (`GM_PRO_REV_11`). VERIFIED.

| Function | GPIO |
|---|---|
| heaterPin | 14 |
| altPin | 47 (SimpleRelay, used when the board is not dual boiler; `GaggiMateController.cpp:100`) |
| pumpPin / pumpSensePin (zero-cross) | 9 / 21 |
| valvePin | 10 |
| pressureScl / pressureSda | 41 / 42 |
| maxSckPin / maxCsPin / maxMisoPin | 6 / 7 / 4 |
| brewButtonPin / steamButtonPin | 38 / 48 |
| scaleClkPin / scaleDat0Pin / scaleDat1Pin | 17 / 18 / 39 |
| sunriseSclPin / sunriseSdaPin | 44 / 43 (UART0 pins; not needed on V3) |
| ext1..ext5 | 1, 2, 8, 12, 13 (ext4 = 12 = UART RX, ext5 = 13 = UART TX) |
| capabilities | dimming and pressure |
| adcRates | `{500, 0, 0, 0}` samples per second on channel 0 |

None of these GPIOs is in the 33 to 37 range that octal-PSRAM modules reserve.
DERIVED from the pin list and the N8R8 module family.

### 4.4 Drivers and libraries that matter for the port

| ID | Fact | Status | Source |
|---|---|---|---|
| L-120 | The pressure ADC driver hardcodes `ADS1115(0x48, &Wire1)`, gain index 0 (+/-6.144 V), data rate code 7 (860 SPS), single-shot mode, a 400 kHz I2C clock, a total rate budget of 570 SPS, and 16-bit scaling (`ADC_STEP = 6.144 / 32767`). | VERIFIED | `gm:.../peripherals/ADSAdc.cpp:13-26`, `ADSAdc.h:13-17` |
| L-121 | The library list uses `robtillaart/ADS1X15` (which has both ADS1015 and ADS1115 classes), `robtillaart/MAX31855`, a GaggiMate fork of the PSM library, `NayrodPID`, nanopb and NimBLE. | VERIFIED | `gm:lib/GaggiMateController/library.json` |
| L-122 | Dimmed pump: `_psm(sense_pin, ssr_pin, 100, FALLING, 1, 4)`. Same edge as Gaggiuino (L-042). The last argument differs (4 versus 6). | VERIFIED | `gm:.../peripherals/DimmedPump.cpp:7` |
| L-123 | Thermocouple (MAX31855 over SPI), brew and steam inputs, and the dual-HX711 scale (CLK plus two data lines) exist in GaggiMate with the same shape as on V3. | VERIFIED | `ControllerConfig.h`, `peripherals/` listing |
| L-124 | GaggiMate's documented pressure transducer is 0 to 1.6 MPa, 5 V supply, 0.5 to 4.5 V output. Gaggiuino's transducer range was not checked. The scale is configurable (`PressureSensor::setScale`). | VERIFIED (GaggiMate), UNVERIFIED (Gaggiuino) | `docs.gaggimate.eu/docs/sourcing-pcb`, `PressureSensor.cpp` |
| L-125 | An unused namespace-scope `const ControllerConfig` still ends up in the binary: it holds a `std::string`, so it has a constructor that runs at boot. With the V3 config unguarded, the stock `controller` env grew from 735,153 B to 735,589 B of flash (+436 B) and from 61,812 B to 62,132 B of RAM (+320 B). Guarded by `#ifdef GAGGIUINO_V3`, stock returns to exactly 735,153 B and 61,812 B and the board name string is absent. The v3 env is 736,081 B and 62,132 B. | VERIFIED | Builds of 2026-12-05, `ControllerConfig.h` |
| L-126 | In normal (non dual-boiler) mode `altPin` is a `SimpleRelay` driven by relay-control index 1 from the display. The display sends it only for an active grind process when the "alt relay function" setting is grind (the default). It is switched off in `stopOutputs()` and on ping timeout. So SSR2 on J9 stays off during brew and steam; do not wire a load to it that must not switch with the grinder. Answers Q-05. | VERIFIED | `GaggiMateController.cpp:100,235,303-325,556,597`; `src/display/core/Controller.cpp:1092-1095,1205-1206`; `Settings.h:641` |
| L-127 | ADS1015 support, checked in `robtillaart/ADS1X15` 0.5.4 (the version in `.pio/libdeps`, pinned by `^0.5.2`). The `ADS1015` class sets `_bitShift = 4`, so `getValue()` returns the 12-bit result and +/-6.144 V full scale is 2047 counts (about 3 mV per count). Data-rate codes 0 to 7 are 128, 250, 490, 920, 1600, 2400, 3300, 3300 SPS (ADS111x: 8, 16, 32, 64, 128, 250, 475, 860). Same address 0x48, same single-shot request path, same `isReady()`. Patched in `ADSAdc.h/.cpp` behind `-DGM_ADC_ADS1015`: `ADC_STEP` 6.144 / 2047, code 3 (920 SPS, about 1.09 ms), `ADC_CONVERSION_WAIT_US` unchanged at 1400. Compiles; not run against a real ADS1015. Side effects: resolution about 0.012 bar per count (was about 0.0005), and `PressureSensor::_adc_floor` truncates 0.5 V to 166 counts (166.6 exact), a worst case of about 0.007 bar of offset. | VERIFIED (library, build), BENCH (behaviour on the chip) | `ADS1X15.cpp:256-289,569-616,678-725`, `README.md:284-293`, `ADSAdc.h:13-35`, `PressureSensor.cpp:8-9` |
| L-128 | Board selection in the V3 build: `detectBoard()` under `#ifdef GAGGIUINO_V3` sets `_config = GAGGIUINO_V3_ESP`, logs `Using Board: ... (fixed, no autodetect)` and returns; the stock loop sits in the `#else` branch. GPIO40 and GPIO11 are never configured, so the adapter needs no divider. The stock `controller` binary is unchanged (735,153 B, 61,812 B). The V3 binaries are about 10 KB smaller (725,037 B ADS1015, 725,133 B ADS1115, 61,780 B RAM both) because the loop is gone. Of that, 22 ADC-related symbols (3,652 B, from `analogReadMilliVolts`) are in the stock ELF and not in the V3 one; the rest was not traced. Builds only, nothing run on hardware. | VERIFIED (build, binary strings, symbols), BENCH (behaviour) | `GaggiMateController.cpp:472-479,504`, builds of 2026-12-05 |
| L-129 | Hardware check in the V3 build (`GaggiuinoV3Check.cpp`, pure logic in `BoardCheck.h`). MAX31855: 3 frames 120 ms apart, reserved bits D3 and D17 zero, fault bit D16 equals OR of D2..D0, not all 0 or all 1, cold junction in -40..125 C and within 1 C across frames. ADC: probe at 0x48, then one single-shot conversion at data-rate code 0 (ADS1015 128 SPS about 7.8 ms, ADS1115 8 SPS about 125 ms); windows 4 to 30 ms and 90 to 250 ms. Failure: 3 tries, log the reason, restart, as stock detection does. Limits: it checks the peripherals, not an identity, and the zero-cross and switches are not checked. Builds: 728,665 B / 62,644 B (ADS1015), 728,729 B (ADS1115); stock unchanged at 735,153 B / 61,812 B. Host tests: 18 new tests pass, 6 deliberate mutations of the logic each fail tests; 7 of 8 older suites pass (`test_ota_loadtest` needs POSIX sockets, not buildable on Windows). Run with a scratchpad `ziglang` compiler using the native env's flags, not through `pio test`. Not run on hardware. | VERIFIED (host tests, builds), BENCH (behaviour on the board) | `BoardCheck.h`, `GaggiuinoV3Check.cpp`, `test/test_board_check/` |
| L-130 | An existing board fits the socket: **RedPill for GaggiaBoard V2/V3** on PCBWay (published 2026-01-05, CC BY-SA 3.0, gerbers, BOM and a schematic image linked, no price shown, no repo). Its schematic image, read directly, shows an ESP32-S3-MINI-1-N8 (8 MB flash, no PSRAM) on two 1x20 headers. Every control signal is on the GaggiMate Pro GPIO (heater 14, SSR2 47, pump 9, zero-cross 21, valve 10, I2C 41/42, MAX31855 6/7/4, switches 38/48, scale 17/18/39). The display UART is on IO44 (RX, from PA3) and IO43 (TX, from PA2) via solder jumpers, not on 12/13. It has no regulator (3V3 from the host), USB VBUS through an S1M diode onto the 5V net, 10 k pull-ups on EN and IO0, a 100 k / 10 k detect divider (about 300 mV, border of IDs 2 and 3, both identical configs), and no pull-down on IO9, no HX711 protection, no BOOT or EN buttons. `GAGGIUINO_V3_ESP` was corrected to UART 44/43 with the SoftWire bus on 43/44 disabled; upstream's Max config already uses 44/43 for the display UART. Full table in ADAPTER.md. | VERIFIED (schematic image, single source), UNVERIFIED (solder jumper defaults, build quality, price) | `ADAPTER.md`, <https://www.pcbway.com/project/shareproject/RedPill_for_GaggiaBoard_V2_V3_e27929bf.html>, `ControllerConfig.h` `GM_MAX_REV10`, `GAGGIUINO_V3_ESP` |
| L-131 | The RedPill page has 2 comments. A plain-text extraction of the page does not return them; they were read from the accessibility tree in the owner's Chrome on 2026-12-05. 2026-02-06, member "Инжик": "For what this is?". 2026-02-07, the author "The Vas": **"I used it to convert GaggiaBoard V2 to be Gaggimate LEGO compatible e.g."** So the author's own claim is that the RedPill made a **V2** board "GaggiMate Lego compatible". The description is one line ("ESP32-S3 pill for GaggiaBoard V2/V3"). The page shows no firmware, photos, test results or repo; the only other trace is a gallery image named "mounted redpill for gaggimate.png". "Lego compatible" most likely means the pin map matches the `GM_PRO_LEGO` config (ID 3), whose GPIOs are the same as Pro Rev 1.0 (L-111, L-130): an inference. That it ran GaggiMate, and that it works on V3, are not shown. | VERIFIED (comment text), DERIVED (meaning of "Lego compatible"), UNVERIFIED (that it ran GaggiMate, V3) | RedPill page comments, `ControllerConfig.h:130-198` |
| L-132 | Prior art for Gaggiuino to GaggiMate: nobody was found who ran GaggiMate on a Gaggiuino board. Closest is upstream issue #119 "Gaggia - GCP Gaggiuino V3 (or lower)" (AnomalRoil, a Classic Pro with legacy Gaggiuino; opened 2025-02-26, closed 2026-01-20). The maintainer replied on 2025-02-27 that "The wiring and connecting components are similar, you can drop in the GaggiMate PCB and Screen", and that he was not sure he should write a conversion guide ("feels a bit like a declaration of war"). The reporter then ordered only the GaggiMate Pro PCB and a screen (AliExpress), reused the temperature and pressure sensors and the button wiring, called it "more or less a drop-in replacement", and found only the screen connectors and some short cables hard. That swaps the controller board; it does not run GaggiMate on the Gaggiuino board. No photos or schematics were posted. Of the 11 upstream issues that match "gaggiuino", #119 is the only board request. No Gaggiuino mention on the docs pages read (landing, flashing, first start, configuration, troubleshooting, Lego and PCB sourcing, DeLonghi guide). Not read: Pinout, Wiring, Kit Build, the Gaggia and Silvia install guides. The Discussions search returned 404, Discord was not searched, and no Reddit or home-barista thread was found. | VERIFIED (issue text and dates via `gh`), UNVERIFIED (docs pages, searched through a summarising fetch tool) | <https://github.com/jniebuhr/gaggimate/issues/119> |
| L-133 | The "Lego" route in the docs is a parts list, with no wiring guide: ESP32-S3 DevKit N8R2, RoboDyn AC dimmer, 1-channel SSR, TXS0102 level converter, ADS1115, MAX31855 board, AC SSR 40-DA and a LilyGo T-RGB 2.1" display. The route includes a display, so it is not display-less. Upstream enabled the config with PR #200 "Allow lego pro build to be used" (merged 2025-05-17, empty description). | VERIFIED (PR metadata via `gh`), VERIFIED (docs page text via a summarising fetch tool, part names approximate) | <https://docs.gaggimate.eu/docs/sourcing-lego>, <https://github.com/jniebuhr/gaggimate/pull/200> |

## 5. Display

| ID | Fact | Status | Source |
|---|---|---|---|
| L-200 | Supported panels in the display firmware: LilyGo T-RGB 2.1" (round, 480x480), a Waveshare 480x480 RGB driver with a TCA9554 I/O expander, and three AMOLED variants, all configured 466x466. No rectangular panel driver exists. | VERIFIED | `gm:src/display/drivers/`, `AmoledDisplay/pin_config.h:38-93`, `Waveshare/utilities.h:5-6` |
| L-201 | The UI is generated with EEZ Studio for 480x480. `screens.c` has repeated `lv_obj_set_size(obj, 480, 480)` and 23 lines mentioning 480. | VERIFIED | `gm:src/display/ui/default/eez/screens.c` |
| L-202 | The Waveshare driver's target board is not named in the code. The pin set looks like the Waveshare ESP32-S3-Touch-LCD-2.1 (round). | UNVERIFIED | `gm:src/display/drivers/Waveshare/utilities.h` |
| L-203 | Display stack: LVGL 8.4.0, GFX Library for Arduino 1.5.9, SensorLib 0.2.3 (touch controllers), ESP32 Arduino core via `espressif32@6.12.0`. | VERIFIED | `gm:platformio.ini:16, 94-96` |
| L-204 | Driver selection happens in `Controller::setupPanel()`. It tries a result cached in NVS (`panel` prefs) first, then probes in order: LilyGo (`isCompatible()` reads `LILYGO_DETECT_PIN = 8`), AMOLED (probes I2C devices for three variants), Waveshare. If none match it prints "No compatible display driver found" and reboots. `gaugeSetpointsInside` is set per panel type. A new panel needs a new `Driver` subclass, a new `PANEL_*` value and one more branch in both places. | VERIFIED | `gm:src/display/core/Controller.cpp:197-250`, `LilyGoDriver.cpp:8-9`, `AmoledDisplayDriver.cpp:25-36`, `Driver.h` |
| L-205 | Candidate square 480x480 touch boards (all UNVERIFIED, from search snippets): Waveshare ESP32-S3-Touch-LCD-4 (IPS, capacitive touch on I2C GPIO7/GPIO15, I/O expander on GPIO8/9, 16 MB flash, 8 MB PSRAM, hardware V3.0 and V4.0 exist) and Guition ESP32-S3-4848S040 (ST7701S RGB panel with 3-wire SPI init, GT911 touch, sold with revision differences). | UNVERIFIED | Waveshare wiki, ESPHome devices page |
| L-206 | A square 480x480 panel keeps the UI unchanged. A wide panel such as 800x480 would need the EEZ project redone. | DERIVED from L-201 | |
| L-207 | **Waveshare ESP32-S3-Touch-LCD-4** (SKU 28154; the non-touch SKU is 30871), from the vendor documentation page <https://docs.waveshare.com/ESP32-S3-Touch-LCD-4> (read 2026-12-05 in the owner's Chrome after the site's automatic check cleared; the fetch tool got HTTP 403). 4 inch, 480x480, ESP32-S3N16R8 (16 MB flash, 8 MB PSRAM), TCA9554PWR expander, power from USB-C or 7 to 36 V DC on a 10-pin terminal block (XL1509 buck), CAN (TJA1051), RS485 (SP3485), RTC, battery charger, buzzer, TF slot, BOOT and RESET buttons. Pins: HSYNC 38, VSYNC 39, DE 40, PCLK 41, LCD_CS 42, LCD SPI SDA 1 and SCL 2; red R1..R5 = 46, 3, 8, 18, 17; green G0..G5 = 14, 13, 12, 11, 10, 9; blue B1..B5 = 5, 45, 48, 47, 21; I2C SDA 15 and SCL 7 (V2 to V4; V1 has the expander on 8/9); touch INT 16; USB 19 and 20; TF MOSI 1, SCK 2, MISO 4, CS on EXIO3; CAN RX 0 and TX 6; RS485 on GPIO43 (RX) and 44 (TX). Expander: EXIO0 touch reset, EXIO1 BL_EN, EXIO2 LCD reset, EXIO3 SD_CS, EXIO4 BLC, EXIO5 buzzer, EXIO6 RTC INT, EXIO7 DO1. The page warns that the V1 to V3 schematic pin tables disagree with its RS485 note and says to follow the example code of the matching version. | VERIFIED (vendor page text), UNVERIFIED (touch IC model, how brightness is controlled, LCD init sequence and timing, header GPIOs, price, which hardware version is sold now) | docs.waveshare.com page above |
| L-208 | The existing Waveshare driver (`src/display/drivers/Waveshare/`, for the round 2.1 and 2.8 inch boards) matches the 4 inch board on HSYNC, VSYNC, DE, PCLK, every RGB data pin, the LCD SPI pins (1 and 2), I2C (15 and 7), touch INT (16), the TCA9554PWR expander and ST7701 init over bit-banged SPI. It differs on: backlight (PWM on GPIO6 there; on the 4 inch GPIO6 is CAN TX and the backlight goes through the expander), LCD chip-select (expander EXIO3 there, GPIO42 here), LCD reset (EXIO1 vs EXIO2), touch reset (EXIO2 vs EXIO0), SD wiring (SDMMC CLK 2, CMD 1, DAT 42 there; MOSI 1, SCK 2, MISO 4 and CS EXIO3 here), the ST7701 init and RGB timing (unknown for the 4 inch), and UART (the 2.1 inch driver uses plain TX 43 and RX 44; on the 4 inch those pins feed the RS485 transceiver, so there is no TTL UART on them). The panel code stops the build unless `BOARD_HAS_PSRAM` is set, which fits a 16 MB, 8 MB PSRAM board. A 4 inch driver is therefore a variant of `WavesharePanel` with new pins, backlight and init. | VERIFIED (repo code and L-207), DERIVED (the comparison) | `Waveshare/utilities.h`, `WavesharePanel.cpp`, `WaveshareDriver.h` |
| L-209 | **Guition ESP32-S3-4848S040**, from a community ESPHome device page (single source, not cross-checked): 480x480 ST7701S, GT911 touch, 16 MB flash, 8 MB octal PSRAM. HSYNC 16, VSYNC 17, DE 18, PCLK 21; red 11, 12, 13, 14, 0; green 8, 20, 3, 46, 9, 10; blue 4, 5, 6, 7, 15; LCD init over 3-wire SPI straight from the ESP32 (CS 39, CLK 48, MOSI 47), so no expander; backlight PWM on GPIO38; touch I2C SDA 19, SCL 45; relays on 40, 2, 1. It uses the strapping pins 0, 3, 45 and 46. Header GPIOs, UART, supply input and revisions are not stated, and the init sequence is not on the page (ESPHome's driver holds it). | UNVERIFIED (community, single source) | <https://devices.esphome.io/devices/Guition-ESP32-S3-4848S040> |

## 6. Gap analysis: V3 versus GaggiMate Pro

| Area | V3 | GaggiMate | Gap |
|---|---|---|---|
| MCU | STM32F411 BlackPill (no radio) | ESP32-S3 (Wi-Fi, BLE) | Swap MCU through the socket (adapter). |
| Thermocouple | MAX31855K, SPI1 | MAX31855, SPI | None beyond pin mapping. |
| Pressure ADC | ADS1015 (L-041), 5 V, 0x48 | ADS1115 hardcoded (L-120) | Replace the chip or patch the driver. |
| Pump | Optotriac + triac, zero-cross, FALLING | PSM dimming, zero-cross, FALLING | Tune the PSM timing argument. |
| Heater | 5 V SSR output on PA15 | `heaterPin` to SSR | Pin mapping only. |
| Valve | AQH SSR on PC13 | `valvePin` | Pin mapping only. |
| Scale | Dual HX711, **5 V supply** on J8 | Dual HX711, 3.3 V GPIO | Level shift or run the HX711 at 3.3 V. |
| Switches | PC14, PC15 dry contacts, no external pull-ups | `brewButtonPin`, `steamButtonPin` | Use internal pull-ups (check in code). |
| Display link | J1 UART2 (5 V, TX, RX, GND) | `enableUart(ext4, ext5)` | Wire J1 to the display ESP32. |
| Board detect | n/a | Divider on GPIO11 / GPIO40 | Patched: the V3 build skips detection (D-08, L-128). No divider needed. |
| Display | Nextion | Round 480x480 or 466x466 | New driver for a square 480x480 panel. |

## 7. Adapter pin map (proposed)

Reuses the Pro Rev 1.1 GPIOs so existing code paths and pin choices carry over.
DERIVED from sections 2.4 and 4.3. BENCH check against the physical board
before building the adapter.

| Signal | V3 net | BlackPill header pin | ESP32-S3 GPIO |
|---|---|---|---|
| Heater SSR1 | PA15 | P1 10 | 14 |
| SSR2 ("alt" relay, role to confirm) | PA8 | P1 5 | 47 |
| Pump triac drive | PA1 | P2 14 | 9 |
| Zero-cross sense | PA0 | P2 15 | 21 |
| Valve SSR | PC13 | P2 19 | 10 |
| ADC I2C SCL | PB6 | P1 14 | 41 |
| ADC I2C SDA | PB7 | P1 15 | 42 |
| MAX31855 SCK | PA5 | P2 10 | 6 |
| MAX31855 MISO | PB4 | P1 12 | 4 |
| MAX31855 CS | PA6 | P2 9 | 7 |
| Brew switch | PC14 | P2 18 | 38 |
| Steam switch | PC15 | P2 17 | 48 |
| Scale CLK | PB0 | P2 7 | 17 |
| Scale D1 | PB8 | P1 16 | 18 |
| Scale D2 | PB9 | P1 17 | 39 |
| Display link, controller RX (to PA3) | PA3 | P2 12 | 44 (was 12; corrected, L-130) |
| Display link, controller TX (to PA2) | PA2 | P2 13 | 43 (was 13; corrected, L-130) |
| 5 V / GND / 3V3 | | P1 18, 19, 20 and P2 1, 2, 3 | n/a |

Not wired in this proposal: J5 (PB15, P1 4), Qwiic bus use beyond the shared
I2C1, the second I2C port (PB10, PB3), SPI MOSI (PA7), J27 UART1.

## 8. Risk register

| ID | Risk | Severity | Mitigation | Status |
|---|---|---|---|---|
| R-01 | HX711 data lines are 5 V logic into ESP32-S3 pins, which are not 5 V tolerant (J8 pin 4 = 5 V, section 2.3). Can damage the ESP32. | High | Run the HX711 at 3.3 V, or divide or level-shift D1 and D2 on the adapter. Do not connect a scale until done. | Open |
| R-02 | ADC mismatch: board has an ADS1015, firmware expects an ADS1115 (L-041, L-120). Pressure readings would be wrong or init would fail. | High | Replace U4 with an ADS1115 in the same package (confirm pin-compatible footprint), or patch `ADSAdc` for 12-bit and the ADS1015 data-rate codes. | Firmware side done (D-07, L-127): `controller-gaggiuino-v3` builds for the ADS1015, `controller-gaggiuino-v3-ads1115` for a swapped chip. Residual risk: flashing the env that does not match U4 (an ADS1115 on the ADS1015 settings runs at 64 SPS and errors), and no run on a real chip yet. Check the marking on U4 (Q-01) before flashing. |
| R-03 | I2C timing: 10 k pull-ups and a TXS0102 on the path (L-017) against GaggiMate's 400 kHz and 500 SPS schedule. | Medium | Scope SCL/SDA rise times. Lower `adcRates` in the config or reduce the pull-up values. | BENCH |
| R-04 | Pump dimming on the wrong zero-cross timing could chop the pump badly or fire the triac at the wrong phase. | Medium | Verify the PA0 pulse with a logic analyser. The last PSM constructor argument is 6 in Gaggiuino and 4 in GaggiMate: start there and tune. Test with a resistive load or a dimmer lamp first. | BENCH |
| R-05 | Board detect: no config match means an endless reboot (L-112). | Medium | Add a V3 config and either a divider (ID 7, around 750 mV, window 700 to 799 mV) or a patch that skips detection. | Done in firmware (D-08, L-128): the V3 build skips detection and uses `GAGGIUINO_V3_ESP` directly, so there is no divider to build. It then verifies the hardware (L-129): a MAX31855 and the expected ADS1x15 must answer, three tries, then log and restart. Residual risk: this proves the peripherals, not an identity, and it has not run on hardware. A wrong or miswired board now ends in a logged restart loop with every output unconfigured, instead of silently running. |
| R-06 | Power: two regulators (IC1 and the module's own) on one 3.3 V net, and USB 5 V back-feeding the PSU rail. | Medium | Pick one 3.3 V source. Add a Schottky diode in the USB 5 V path, or cut the dev board's VBUS to rail link. | Open |
| R-07 | Boot-time pin states: ESP32-S3 strapping and JTAG pins at reset (GPIO0, 3, 45, 46, 39 to 42) could glitch outputs. The chosen mapping uses GPIO39, 41, 42 for inputs and I2C only. Outputs are on 9, 10, 14, 47. | Medium | Keep outputs off strapping pins. Confirm the pull-downs hold the SSR and valve off during reset. PA1 (pump) has no pull-down: add one on the adapter. | Open |
| R-08 | Mains safety: the board carries mains. A firmware fault could leave the heater on. | High | Keep GaggiMate's thermal-runaway and link-loss logic unmodified. Bench-test with loads disconnected. Use an isolation transformer and RCD for any live test. Keep an independent thermal cutout in the machine. | Standing |
| R-09 | Licence: GaggiMate firmware is CC BY-NC-SA 4.0. Distributing a derivative must stay non-commercial and share-alike. Upstreaming needs a signed CLA (`CONTRIBUTING.md`, `.clabot`). | Low | Personal use is fine. Keep changes isolated to ease a PR. | Info |
| R-10 | The Eagle V3 file is marked WIP and the real board may differ (L-004). | Medium | Verify every mapped pin on the physical board before building anything. | BENCH |
| R-11 | The RedPill module has no PSRAM, but the controller board JSON assumes octal PSRAM (`qio_opi`, `BOARD_HAS_PSRAM`). The framework config has boot-time PSRAM init off, so a missing chip probably does not abort the boot (not verified). | Medium | Read the first boot log. If it fails, add a `qio_qspi` board variant without the PSRAM flag. | BENCH |
| R-12 | Default state of the RedPill solder jumpers SJ1 to SJ5 is not readable from the schematic. SJ2 and SJ3 must join IO44 and IO43 to PA3 and PA2 for the display link. | Medium | Read the gerbers or inspect the board. | Open |
| R-13 | With the RedPill, `ext1` to `ext3` (GPIO 1, 2, 8) reach J27 pins 3 and 2 and J5 pin 2 on the main board, and `detectAddon()` probes I2C on GPIO 8 and 2. | Low | Keep J5 and J27 empty in use. | Open |
| R-14 | The only public claim that the RedPill works with GaggiMate is one line from its author, about a V2 board (L-131). No firmware, photos or test report exist, and nobody else was found using it (L-132). Pin map and schematic look right on paper (L-130); everything else is untested. | Medium | Treat the first power-up as bring-up, not a drop-in (PLAN phase 2). Consider asking the author (Q-08). | Open |

## 9. Decision log

| ID | Date | Decision | By | State |
|---|---|---|---|---|
| D-01 | 2026-12-05 | Target board: socketed-BlackPill Gaggiuino PCB v3. | Owner | Decided |
| D-02 | 2026-12-05 | Display must be a simple touch display, not the round one GaggiMate uses. | Owner | Decided |
| D-03 | 2026-12-05 | Approach: replace the BlackPill with an ESP32-S3 adapter running the GaggiMate controller firmware, and add a separate ESP32-S3 touch display on J1. | Assistant (recommended) | Proposed, not yet confirmed by the owner |
| D-04 | 2026-12-05 | Rejected for now: porting the controller firmware to STM32 (depends on `esp_timer`, FreeRTOS, `Wire1.begin(sda, scl)`, NimBLE, ESP OTA). | Assistant | Proposed |
| D-05 | 2026-12-05 | Display direction: a square 480x480 capacitive panel so the UI stays unchanged. | Assistant (recommended) | Proposed |
| D-06 | 2026-12-05 | Fork of `jniebuhr/gaggimate` created under the owner's GitHub account (public), shallow clone, working branch `gaggiuino-v3-port`, `upstream` remote kept. Docs added at the repo root, committed as `9b4a5ed` and pushed to the fork branch. | Owner (asked), Assistant (did) | Done |
| D-07 | 2026-12-05 | ADC route: patch `ADSAdc` for the ADS1015 (behind `-DGM_ADC_ADS1015`) instead of replacing U4. The default ADS1115 path stays untouched, and a second env covers a swapped chip. | Owner (chose), Assistant (did) | Decided, implemented, builds |
| D-08 | 2026-12-05 | Board detection: patch `detectBoard()` to skip detection when built with `-DGAGGIUINO_V3`, instead of fitting an ID 7 divider on the adapter. The owner first picked the divider, then switched to the patch in the same session. The registration call in `main.cpp` was removed as redundant. | Owner (chose), Assistant (did) | Decided, implemented, builds |
| D-09 | 2026-12-05 | Adapter route: order the RedPill rather than design a custom adapter. Adopt its pin mapping, including the display UART on GPIO44/43, as the reference mapping for any custom adapter too. | Assistant (recommended). Owner, same day: treat the RedPill as the plan and do not build a custom adapter. | Decided as the plan. Not ordered. The owner is still weighing whether to stay on the current BlackPill and Gaggiuino instead (see HANDOVER). |

## 10. Open questions

| ID | Question | Why it matters |
|---|---|---|
| Q-01 | Which ADC chip is actually on the owner's board (read the marking on U4)? It decides which env to flash: `controller-gaggiuino-v3` (ADS1015) or `controller-gaggiuino-v3-ads1115`. | R-02. |
| Q-02 | Is the HX711 module powered from 5 V on the owner's setup, and do they use a scale at all? | R-01. |
| Q-03 | Which square touch panel will be used? Recommended: the Waveshare ESP32-S3-Touch-LCD-4 (L-207, L-208): vendor documentation, and nearly the same pins as the existing Waveshare driver. The Guition 4848S040 (L-209) is the cheaper alternative with community-only data. Owner's decision, it is a purchase. | Driver work in the plan. |
| Q-04 | ~~Is there an existing ESP32-S3 board in the BlackPill footprint?~~ Yes, the RedPill (L-130). Still open for the owner: order it, or build a custom adapter (D-09)? | Plan phase 2. |
| Q-05 | ~~What does GaggiMate's `altPin` relay do in normal mode?~~ Answered in L-126: the display's alt relay function, grinder control by default. Still open for the owner: is anything on J9 SSR2 that must not switch with a grind process? | Pin map row 2. |
| Q-06 | Is the IRM-10-5 an isolated module (datasheet)? | L-031, safety notes. |
| Q-07 | Does the owner want the work upstreamed (CLA), or kept as a private port? | How the firmware changes are structured. |
| Q-08 | Ask the RedPill author what "GaggiMate LEGO compatible" meant in practice: which config, whether the PSRAM-less N8 module booted, the default solder jumper states, and whether V3 was tried. He can be reached by a reply on the PCBWay page, which needs a PCBWay login and is a message in the owner's name, so it is the owner's call. | R-11, R-12, R-14. |

## 11. Negative results and dead ends

- ~~No ready-made ESP32-S3 board in the BlackPill footprint was looked for.~~
  Superseded: it was, and the RedPill turned up (L-130).
- No Gaggiuino to GaggiMate conversion guide exists in the places checked, and
  nobody was found running GaggiMate on a Gaggiuino board (L-132). The only
  RedPill and GaggiMate claim is the author's one-line comment (L-131).
- A plain-text extraction of a PCBWay project page drops its comments. Read them
  from the page structure in a real browser.
- The official Gaggiuino hardware or docs pages were not found by search. The
  CoffeeHat repo (by the author of the V3 board) turned out to be the
  authoritative hardware source.
- Full-history clone of the GaggiMate repo is about 955 MB (GitHub API `size`
  of 978,447 KB) and was too slow here. The current tree is about 19 MB.
- Search snippets conflicted about whether "v3" means a socketed or onboard
  MCU. The schematic settles it for the V3 Eagle file; the owner confirmed
  their board is socketed (D-01).
