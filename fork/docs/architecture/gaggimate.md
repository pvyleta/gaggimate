# GaggiMate as the fork found it

## 5. GaggiMate (the firmware being ported)

### 5.1 Architecture and headless mode

Facts: under *Facts from the ledger* below, those of the former ledger's section 5.1.

### 5.2 Board selection

Facts: under *Facts from the ledger* below, those of the former ledger's section 5.2.

### 5.3 Drivers and libraries

Facts: under *Facts from the ledger* below, those of the former ledger's section 5.3.

### 5.4 Prior art

Facts: under *Facts from the ledger* below, those of the former ledger's section 5.4.

## Facts from the ledger

Each under its former ledger ID, as recorded.

### L-100

- **Section:** 5.1 Architecture and headless mode
- **Status:** VERIFIED

Two separate firmwares: controller (`src/controller`, `lib/GaggiMateController`) on the PCB and display (`src/display`) on the screen unit. Both target ESP32-S3 upstream.

**Source:** `gm:platformio.ini:114-125`, `CONTRIBUTING.md`

### L-101

- **Section:** 5.1 Architecture and headless mode
- **Status:** VERIFIED

The controller drives heater, pump, valve and sensors, and holds the safety logic. The display holds UI, Wi-Fi, profiles, web UI, MQTT, HomeKit and shot history. **What upstream calls the thermal runaway shutoff** (wording corrected 2026-12-09, T-77): heater, pump and valve off, latched, when the filtered boiler reading is above 170 C or the sensor fails (a read at or below 0 C, or 10 of the last 20 reads failing). It does not check that the boiler warms while the heater runs; on the BlackPill T-77 added that (L-198), and it has been off since 2026-12-09 (D-T95-1).

**Source:** `CONTRIBUTING.md`, `src/display/plugins/` listing; `lib/GaggiMateController/src/peripherals/Max31855Thermocouple.cpp`, `TemperatureSensor.h`, `GaggiMateController::thermalRunawayShutdown()`

### L-102

- **Section:** 5.1 Architecture and headless mode
- **Status:** VERIFIED

Controller-to-display transport is BLE or a wired UART. The UART link is preferred when both are up. Frames are COBS-framed with CRC-16. The controller can be updated over the UART.

**Source:** `gm:lib/NanoPbComm/src/uart/README.md`

### L-103

- **Section:** 5.1 Architecture and headless mode
- **Status:** VERIFIED

The controller enables the UART with `enableUart(ext4Pin, ext5Pin)`. By the UART README, ext4 is RX and ext5 is TX.

**Source:** `gm:lib/GaggiMateController/src/GaggiMateController.cpp:182`

### L-104

- **Section:** 5.1 Architecture and headless mode
- **Status:** VERIFIED

`display-headless` uses the LilyGo-T-RGB board definition (16 MB flash, octal PSRAM, `default_16MB.csv`), which also fits a generic ESP32-S3 N16R8. Only `display-headless-8m` targets a `seeed_xiao_esp32s3` (8 MB).

**Source:** `gm:platformio.ini:100-112`, `boards/LilyGo-T-RGB.json`

### L-106

- **Section:** 5.1 Architecture and headless mode
- **Status:** VERIFIED

The docs say the web flasher only supports the suggested parts, and other setups need a PlatformIO build flashed over USB.

**Source:** `docs.gaggimate.eu/docs/flashing`

### L-107

- **Section:** 5.1 Architecture and headless mode
- **Status:** VERIFIED (code, PR metadata via `gh`), DERIVED (web UI as the interface), UNVERIFIED (release status)

"Headless" means a screenless **display** board, not a controller-only mode. `display-headless` is built with `-DGAGGIMATE_HEADLESS`, which leaves out the panel drivers and the UI. `HeadlessDriver` gives it an SD slot (GPIO 39 to 42) and the UART to the controller (TX 43, RX 44). The web UI is then the interface: the API doc says the web UI hides display settings on headless firmware, and the AP login is printed on serial. Headless builds use their own OTA files (`display-headless-firmware.bin`, `-filesystem.bin`). The controller has no standalone mode: its heater settings come from the display ("Heaters stay off until the display delivers these"), and after `PING_TIMEOUT_SECONDS` = 20 s without pings it stops the outputs. A headless setup is therefore still two boards. Added upstream by PR #1038 "Allow UART comms and SD card for headless", merged 2026-11-12, before the pinned `gm` commit. Not checked: whether it is in a tagged release.

**Source:** `gm:platformio.ini:100-112`, `HeadlessDriver.h:6-31`, `Controller.cpp:197-200,578`, `docs/websocket-api.yaml:137`, `WebUIPlugin.h:21-24`, `GaggiMateController.h:24`, `.cpp:338,437-438,581-583`

### L-110

- **Section:** 5.2 Board selection
- **Status:** VERIFIED

Each hardware variant is a `ControllerConfig` struct of GPIO numbers and capability flags.

**Source:** `gm:lib/GaggiMateController/src/ControllerConfig.h`

### L-112

- **Section:** 5.2 Board selection
- **Status:** VERIFIED

Stock detection: GPIO40 is driven high, GPIO11 is read with `analogReadMilliVolts`, and `boardId = round(mV / 100 - 0.5)`. Three tries, then `ESP.restart()` forever. A board with no matching config reboot-loops.

**Source:** `GaggiMateController.h:28-29`, `GaggiMateController.cpp:472-496`

### L-120

- **Section:** 5.3 Drivers and libraries
- **Status:** VERIFIED

The pressure ADC driver hardcodes `ADS1115(0x48, &Wire1)`, gain index 0 (+/-6.144 V), data rate code 7 (860 SPS), single-shot mode, a 400 kHz I2C clock, a total rate budget of 570 SPS, and 16-bit scaling (`ADC_STEP = 6.144 / 32767`).

**Source:** `gm:.../peripherals/ADSAdc.cpp:13-26`, `ADSAdc.h:13-17`

### L-121

- **Section:** 5.3 Drivers and libraries
- **Status:** VERIFIED

The library list uses `robtillaart/ADS1X15` (which has both ADS1015 and ADS1115 classes), `robtillaart/MAX31855`, a GaggiMate fork of the PSM library, `NayrodPID`, nanopb and NimBLE.

**Source:** `gm:lib/GaggiMateController/library.json`

### L-122

- **Section:** 5.3 Drivers and libraries
- **Status:** VERIFIED

Dimmed pump: `_psm(sense_pin, ssr_pin, 100, FALLING, 1, 4)`. Same edge as Gaggiuino (L-042). The last argument differs (4 versus 6).

**Source:** `gm:.../peripherals/DimmedPump.cpp:7`

### L-123

- **Section:** 5.3 Drivers and libraries
- **Status:** VERIFIED

Thermocouple (MAX31855 over SPI), brew and steam inputs, and the dual-HX711 scale (CLK plus two data lines) exist in GaggiMate with the same shape as on V3. The brew and steam inputs use `INPUT_PULLUP`, which suits the V3's dry contacts with no external pull-ups.

**Source:** `ControllerConfig.h`, `peripherals/` listing, `peripherals/DigitalInput.cpp:9`

### L-124

- **Section:** 5.3 Drivers and libraries
- **Status:** VERIFIED (GaggiMate), UNVERIFIED (owner's transducer)

GaggiMate's documented pressure transducer is 0 to 1.6 MPa, 5 V supply, 0.5 to 4.5 V output. The transducer on the owner's machine was not checked. The scale is configurable (`PressureSensor::setScale`), so a different range is a setting, not a hardware change.

**Source:** `docs.gaggimate.eu/docs/sourcing-pcb`, `PressureSensor.cpp`

### L-125

- **Section:** 5.2 Board selection
- **Status:** VERIFIED

An unused namespace-scope `const ControllerConfig` still ends up in the binary: it holds a `std::string`, so it has a constructor that runs at boot. Unguarded, a V3 config grew the stock `controller` env from 735,153 B to 735,589 B of flash (+436 B) and from 61,812 B to 62,132 B of RAM (+320 B). Guarded by `#ifdef GAGGIUINO_V3`, stock returns to exactly 735,153 B and 61,812 B.

**Source:** Builds of 2026-12-05, `ControllerConfig.h`

### L-126

- **Section:** 5.3 Drivers and libraries
- **Status:** VERIFIED

In normal (non dual-boiler) mode `altPin` is a `SimpleRelay` driven by relay-control index 1 from the display. The display sends it only for an active grind process when the "alt relay function" setting is grind (the default). It is switched off in `stopOutputs()` and on ping timeout. So SSR2 on J9 stays off during brew and steam; do not wire a load to it that must not switch with the grinder.

**Source:** `GaggiMateController.cpp:100,235,303-325,556,597`; `src/display/core/Controller.cpp:1092-1095,1205-1206`; `Settings.h:641`

### L-132

- **Section:** 5.4 Prior art
- **Status:** VERIFIED (issue text and dates via `gh`), UNVERIFIED (docs pages, searched through a summarising fetch tool)

Nobody was found who ran GaggiMate on a Gaggiuino board. Closest is upstream issue #119 "Gaggia - GCP Gaggiuino V3 (or lower)" (opened 2025-02-26, closed 2026-01-20). The maintainer replied that "The wiring and connecting components are similar, you can drop in the GaggiMate PCB and Screen", and that he was not sure he should write a conversion guide. The reporter ordered a GaggiMate Pro PCB and a screen and reused the sensors and switch wiring. That swaps the controller board; it does not run GaggiMate on the Gaggiuino board. No Gaggiuino mention on the docs pages read. Not searched: Discord, Reddit, home-barista.

**Source:** <https://github.com/jniebuhr/gaggimate/issues/119>

### L-136

- **Section:** 5.1 Architecture and headless mode
- **Status:** VERIFIED (source reading, builds)

How GaggiMate "headless" works. It is the display firmware compiled with `-DGAGGIMATE_HEADLESS`: the build filter drops `src/display/ui/` and all panel drivers except `HeadlessDriver.cpp`, and drops LVGL, GFX and SensorLib. `Controller::setup()` skips `DefaultUI` and `ui->init()`; everything else is unchanged: LittleFS or SD, profiles, the plugin set (Web UI, MQTT, HomeKit or mDNS, BLE scales, shot history), Wi-Fi. Wi-Fi joins the saved network, else starts an access point at `4.4.4.1` and prints the SSID and password on serial. The web UI is the only interface besides the machine's own switches, which the controller forwards as button states 0 to 3. The status frame sends `hl: true`, so the web UI hides display settings. OTA pulls `display-headless-*.bin`. Link to the controller: UART if the driver reports it (`enableUart(rx, tx)` then `comms.init`), BLE as fallback, UART preferred; COBS plus CRC-16 framing, 250 ms keepalives, protocol version 16, a mismatch blocks control and leaves OTA only. The display pings every 2 s; the controller stops heater, pump and valve if it hears nothing for 20 s, and a latched thermal fault is not cleared by a timeout. Components needed: a controller board with controller firmware, a display-side ESP32-S3 running `display-headless*`, the 4-wire J1 cable (5 V, TX, RX, GND), a built web UI bundle, and a phone or PC on Wi-Fi; an SD card is optional. **Gotcha:** the web UI is embedded from `src/display/webassets/`; without `scripts/build_webui.sh` the pre-build hook writes an empty stub (`web_ui.bin` is 1 byte after a fresh clone; T-01 built the real bundle on 2026-12-06 and it is now 786,236 B in this tree, git-ignored), so a headless firmware built from a fresh clone serves an empty UI until `build_webui.sh` has run. Not run on hardware.

**Source:** `HeadlessDriver.h/.cpp`; `platformio.ini:100-112`; `Controller.cpp:58-147,198,277-302,491-600`; `Controller.h:22`; `constants.h:5`; `WebSocketHandler.cpp:433`; `WebUIPlugin.h:22`; `GaggiMateController.h:24`, `.cpp:437,581`; `lib/NanoPbComm/src/uart/README.md`; `Protocol.h:28`; `scripts/embed_webui_pre.py`

### L-138

- **Section:** 5.1 Architecture and headless mode
- **Status:** VERIFIED (code reading), DERIVED (the effect on this hardware)

Firmware updates from the web UI. The display checks GitHub releases of `jniebuhr/gaggimate` (`RELEASE_URL`) and offers display and controller updates; an update runs only when the user starts it in the web UI. A headless display update downloads `display-headless-firmware.bin`, the stock build with the UART on GPIO43/44 and SD on 39 to 42, not this module's pins. A controller update downloads `board-firmware.bin`, an ESP32 image, and streams it to the controller over the link, where the STM32 build's `Update.h` stand-in refuses it. So on this hardware a display update from the web UI would cut the link until the module is reflashed over USB, and a controller update cannot succeed (R-17). This describes the stock envs; `display-headless-n16r8` has been changed since (T-02, L-145).

**Source:** `src/display/plugins/WebUIPlugin.h:20-27`, `WebUIPlugin.cpp:45-56,80-90,309`, `fork/stm32/lib/stm32_compat/src/Update.h`
