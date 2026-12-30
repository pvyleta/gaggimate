# Upstream GaggiMate, as far as the fork depends on it

This doc describes how upstream GaggiMate ([jniebuhr/gaggimate](https://github.com/jniebuhr/gaggimate)) is built, in the
parts the fork relies on: its two firmwares, the link between them, board selection on the controller, headless mode,
the update path, the drivers and libraries the STM32 port reuses, weight targets, and prior art. It is for anyone who
changes the port or merges upstream and needs to know what upstream does before the fork's build flags change it. Upstream's code is in
`src/display/`, `src/controller/` and `lib/`; statements about it were checked against this repository on 2026-12-10 and
are VERIFIED (read in source) unless marked otherwise.

## 1. Two firmwares

### 1.1 Controller and display

GaggiMate is two separate firmwares (L-100). The **controller** firmware (`src/controller/`, with nearly all of its
logic in `lib/GaggiMateController/`) runs on the board that switches the machine: it drives the heater, pump, valve and
relays, reads the sensors and holds the safety logic. The **display** firmware (`src/display/`) runs on the screen unit
and holds the rest: the user interface, Wi-Fi, profiles, the web UI, MQTT, HomeKit, BLE scales and shot history, most of
them as plugins that `Controller::setup()` registers (`src/display/core/Controller.cpp`, `src/display/plugins/`)
(L-101). Upstream builds both for the ESP32-S3:

| Env | Firmware | Board definition |
|---|---|---|
| `controller` | controller | `Gaggimate-Controller` (8 MB flash, octal PSRAM, `default_8MB.csv`) |
| `display` | display with a screen | `LilyGo-T-RGB` (16 MB flash, octal PSRAM, `default_16MB.csv`) |
| `display-headless` | display without a screen (section 4) | `LilyGo-T-RGB`, inherited from `display` |
| `display-headless-8m` | the same, for an 8 MB module | `seeed_xiao_esp32s3` |

The fork keeps the split and moves only the controller: `controller-stm32-blackpill` builds the same controller sources
for the Gaggiuino board's STM32F411 BlackPill, and `display-headless-n16r8` extends `display-headless` for the owner's
module. `display-wide-191` extends `display` for the wide touch display. The envs are in `fork/platformio.ini`; [overview.md](overview.md) shows the two boards and the link.

### 1.2 The controller's safety stops

The controller acts on what the display sends, and stops on its own in the cases below. Each stop switches the heater
off, sets the pump's power to 0, closes the valve and switches the alt relay off (`stopOutputs()`, or the same steps in
`thermalRunawayShutdown()`).

- **Over-temperature and failed reads.** `Max31855Thermocouple::loop()` runs every `MAX31855_UPDATE_INTERVAL` and
  calls `GaggiMateController::thermalRunawayShutdown()` when the filtered boiler reading is above `MAX_SAFE_TEMP`, or
  when too many of the last `MAX31855_ERROR_WINDOW` reads failed (`MAX31855_MAX_ERRORS`). A read fails when the chip
  reports an error or gives 0 C or below. The heater calls the same function when its sensor fails during a PID
  autotune, or when an autotune passes `MAX_AUTOTUNE_TEMP`. The values and the files that hold them are in
  [faults-and-watchdog.md section 1](faults-and-watchdog.md#1-the-stops-at-a-glance).
  The shutdown latches `ERROR_CODE_RUNAWAY` and reports it to the display; from then on the controller ignores every
  control command until it restarts. Apart from the latch, `Heater::loop()` keeps the heater off while the sensor is in
  its error state: before the first valid read, and once the error count reaches its limit.
- **What the code calls "thermal runaway" is only these limits.** No upstream check sees whether the boiler warms while
  the heater runs, so a thermocouple that still reads but no longer sees all of the heat is not caught. The fork built
  a heater-rise check for the BlackPill (T-77, L-198); it is on
  ([ADR 43](../adr/0043-the-heater-rise-check-is-on.md)).
- **Link loss.** After `PING_TIMEOUT_SECONDS` without a ping or a control message from the display, the controller
  stops every output (section 2.4).
- **Controller update.** When an update over the UART starts, `onUpdateStart` calls `stopOutputs()`, and control
  commands are ignored while it runs (`isUartUpdating()`).

There is no standalone mode. The heater's PID gains come only from the display, in the `HeaterSettings` message
("Heaters stay off until the display delivers these", `GaggiMateController::setup()`), and the link-loss stop switches
everything off when the display goes quiet. A GaggiMate machine is therefore always two boards (L-107).

On the BlackPill the fork adds stops of its own: the pump gate's zero-cross watchdog (T-71), the stale pressure guard
(T-72), the task watchdog and the fail-safe. They are described in [faults-and-watchdog.md](faults-and-watchdog.md).

## 2. The link between the two

### 2.1 Transports and link selection

The display and the controller talk over BLE or a wired UART, through the `NanoPbComm` library (`lib/NanoPbComm/`;
L-102). Both ends offer both links at once. `LinkSelector` prefers the UART: it takes the session over as soon as the
wire is up, then disconnects BLE and stops scanning or advertising until the wire drops. The display gives the wire a
500 ms head start before it opens BLE (`UART_HEAD_START_MS` in `GaggiMateClient.h`), so a wired board normally never uses
BLE (`lib/NanoPbComm/src/uart/README.md`). The web UI's status event names the active link in `lnk` (`uart`, `ble` or
`none`).

BLE links are bonded and encrypted. The controller bonds the first display at its first boot and from then on serves
only that one. Holding the steam switch at power-on (the water switch, on boards that have one) opens a pairing window
for a replacement display (`isBondingSwitchOn()`, `BleServerTransport.h`). The STM32 build has no radio: with
`GM_NO_BLE`, a transport that never connects (`fork/stm32/lib/compat/src/NoBleServerTransport.h`) takes BLE's place.

### 2.2 The UART

Each end enables the UART with its pins before `init()` (L-103). The controller calls
`_comms.enableUart(_config.ext4Pin, _config.ext5Pin)`: ext4 is its RX and ext5 its TX. On the STM32 the call also names
`Serial2`, which is USART2 on PA3 and PA2, the J1 connector. The display takes its pins from its board driver
(`Driver::getUARTConf()`, section 4.2). The line runs at 460800 baud (`gm_uart::DEFAULT_BAUD` in `UartFraming.h`).

Every frame is `COBS(channel || datagram || crc16) || 0x00`. COBS keeps the body free of zero bytes, so `0x00` ends a
frame and a receiver resynchronises after garbage; the CRC-16 keeps a flipped bit from passing as a valid command.
Frames with a bad CRC, too long (more than `MAX_DATAGRAM` = 1040 bytes of payload) or malformed are dropped. The channel
byte shares the wire: channel 0 carries the protocol messages, 1 the controller firmware update (section 2.5), and 2 the
controller's log and console, which only the fork's `GM_REMOTE_LOG` builds have ([remote-log.md](remote-log.md)).

Each end sends a one-byte keepalive every 250 ms (`KEEPALIVE_INTERVAL_MS`); its bit 0 says whether it hears the other
end. `isConnected()` is true only when a valid frame arrived within the last second (`LINK_TIMEOUT_MS`) and the peer's
keepalive says it hears this end, so a wire that works in one direction only never counts as a link. `disconnect()`
mutes the transport for 2 s (`DISCONNECT_HOLD_MS`), which the peer sees as a dropped link.

### 2.3 Messages and the protocol version

The messages are nanopb structures defined in `lib/NanoPbComm/proto/gaggimate.proto`. nanopb's PlatformIO integration
generates `gaggimate.pb.c` and `.h` from it at build time (`custom_nanopb_protos` in each env). Output control is split
into one message per component, each with a device index: boiler, pump and relay. Relay index 0 is the brew valve and
index 1 the alt relay (section 6.6); indices 2 and 3 exist only on dual-boiler boards. The display sends the commands of
one update together in a single frame, so the controller applies them as a whole. The controller sends its sensor data
every loop pass, about every 250 ms, and the machine's own switches as button states: 0 brew, 1 steam, 2 a water switch
where the board has one, 3 the steam boiler's water sensor on dual-boiler boards.

Both ends carry `PROTOCOL_VERSION` (`lib/NanoPbComm/src/Protocol.h`; 16 on 2026-12-10), and the controller reports its
own in the system info it sends on connect. When the two differ, the display inhibits control and leaves only updates
working: it sends no control messages and no pings (`Controller::updateControl()`, `Controller::loopControl()`), and
reports which side needs updating ("Version mismatch, update controller" or "update display"). Upstream's rule is to
update controller and display together. After an upstream merge, the fork's `test_frozen_link` host test checks that the
module can still talk to the bootloader already on the BlackPill
([upstream-merge.md](../runbooks/upstream-merge.md)).

### 2.4 Pings and the link-loss stop

The display sends a ping every 2 s (`PING_INTERVAL` in `src/display/core/constants.h`) while the link is up and the
protocol versions match, in every state including an error. The controller takes any ping or control message as a sign
of life (`handlePing()`). When it has heard none for more than `PING_TIMEOUT_SECONDS` = 20 s (`GaggiMateController.h`),
`handlePingTimeout()` stops every output and sets `ERROR_CODE_TIMEOUT`, and on its first pass it drops the link with
`disconnect()`, so that the display reconnects and sends its state again. The next ping or control message clears the
timeout. A timeout never clears a latched thermal fault: `handlePingTimeout()` leaves any other error in place. A new
link starts with a full window (`onConnectionChange`).

The check runs once per controller loop pass, about every 250 ms, and divides the elapsed milliseconds by 1000 in whole
numbers before comparing with 20. The stop therefore comes 21 to 21.25 s after the last message (DERIVED from
`GaggiMateController::loop()`; the BlackPill sim's `fork/sim-stm32/tests/plant.robot` tests the stop with that window).

### 2.5 Controller updates over the link

The display can update the controller over the active link: through `UartOtaSender` and `UartOtaReceiver` on the UART
(channel 1, wire format in `UartOta.h`), or `BleOtaSender` and `BleOtaReceiver` on BLE, driven by `ControllerOTA`
(`lib/OTA/`). The display downloads the image to LittleFS, sends its size and MD5, then 1 KB chunks; every chunk is
answered with the next offset the controller expects, so a lost request or answer is fixed by sending again. The
controller writes the image with `Update` into its next OTA partition, checks the MD5 and the image, switches the boot
partition and restarts about 1.5 s later. A transfer that is silent for 30 s is aborted, and the running firmware stays
as it was (`lib/NanoPbComm/src/uart/README.md`).

That path does not work on the BlackPill as upstream built it: upstream's controller image is an ESP32 image, and the
STM32 build has no `Update` to write it: the env without slots refuses, and the slot builds hand the update to the
fork's own bootloader, over the same channel ([firmware-update.md](firmware-update.md)).

## 3. Board selection on the controller

### 3.1 One config per board

Each controller board is a `ControllerConfig` in `lib/GaggiMateController/src/ControllerConfig.h` (L-110): a name, an
autodetect value, the GPIO numbers of every output, sensor and header pin, and capability flags (`dimming`, `pressure`,
`ssrPump`, `ledControls`, `tof`, `dualBoiler`). It also holds the sample rates of the ADC's four channels (`adcRates`,
570 SPS in total at most) and the pressure loop's rate. `GaggiMateController::setup()` builds the peripherals from it:
for example a dimmed pump when `dimming` is set, the ADC and pressure sensor when `pressure` is set, and a second heater
with NTC sensors when `dualBoiler` is set.

The constructor registers upstream's boards, listed here with their autodetect values: Standard Rev 1.x (0), Standard
Rev 2.x (1), Pro Rev 1.0 (2), Pro Lego Build (3), Pro Rev 1.1 (4), Max Rev 1.x (5) and Standard Rev 3.x (6).

### 3.2 Autodetection

At start, `detectBoard()` drives GPIO40 (`DETECT_EN_PIN`) high, waits 10 ms, reads GPIO11 (`DETECT_VALUE_PIN`) with
`analogReadMilliVolts` and computes `boardId = round(mV / 100 - 0.5)` (L-112). It takes the first config whose
autodetect value matches. After three failed tries, 500 ms apart, it waits 5 s and calls `ESP.restart()`, and the next
start does the same, so a board with no matching config restarts forever. No output pin is set up at that point, so the
heater, pump and valve stay inert.

### 3.3 The Gaggiuino V3 config

The fork adds `GAGGIUINO_V3_STM32` to the same header, behind `#ifdef GAGGIUINO_V3`, with STM32duino pin names
([gaggiuino-v3-board.md](../hardware/gaggiuino-v3-board.md) has the pin map). The header stops the build with `#error`
if `GAGGIUINO_V3` is set without `GM_PLATFORM_STM32`. The V3 board has no GaggiMate ID divider, so the V3 build skips
autodetection: `detectBoard()` takes the fixed config and logs it, with no check of the hardware
([ADR 30](../adr/0030-remove-the-boot-time-hardware-check.md))
([ADR 8](../adr/0008-skip-board-detection-in-the-gaggiuino.md)).

The guard keeps the stock `controller` image identical (AGENTS.md, hard rule 3). An unused namespace-scope
`const ControllerConfig` still ends up in the binary, because it holds a `std::string` and so has a constructor that
runs at boot (L-125). Unguarded, the V3 config made the stock image larger; behind the guard the stock image is
unchanged. The measured sizes are in the [lab notebook](../lab-notebook/2026-12-05.md).

## 4. Headless mode

"Headless" in GaggiMate means a display board without a screen, not a controller that runs alone (L-107, L-136).

### 4.1 What the headless build changes

Upstream added headless support in PR #1038, "Allow UART comms and SD card for headless", merged 2026-11-12.
`display-headless` is the display firmware built with `-DGAGGIMATE_HEADLESS`. Its source filter leaves out
`src/display/ui/`, `lv_conf.h` and every panel driver except `HeadlessDriver.cpp`, and its library list leaves out LVGL,
the GFX library and SensorLib. In `Controller::setup()` the flag skips `DefaultUI` and `ui->init()`, and
`setupPanel()` takes `HeadlessDriver` without probing for a panel. Everything else is the same as with a screen:
storage, profiles, the plugins, Wi-Fi and the link to the controller.

A headless setup is still two boards, because the controller has no standalone mode (section 1.2).

### 4.2 HeadlessDriver: the SD card and the UART

`HeadlessDriver` (`src/display/drivers/HeadlessDriver.h` and `.cpp`) gives the build an SD slot and the UART to the
controller. Upstream's pins fit GaggiMate's headless PCB: SD D0 on GPIO39, CLK 40, CMD 41 and D3 42; UART TX on GPIO43,
which reaches the controller's ext4 (its RX), and RX on GPIO44. The fork made each pin a `GM_HEADLESS_*_PIN` build flag
with upstream's value as the default, and `display-headless-n16r8` sets the module's pins: TX 17, RX 18, SD CLK 12,
CMD 11, D0 13 and D3 10 ([ADR 10](../adr/0010-display-the-owner-generic-esp32-s3.md), [module.md](../hardware/module.md)).

`HeadlessDriver::init()` holds the TX pin high from boot until the UART takes it over. On GPIO43 this also keeps the
ESP32-S3's boot console, which starts on that pin, off the controller's RX. The SD card runs through `SD_MMC` in 1-bit
mode, with D3 held high. When a card is mounted, profiles and shot history are kept on it instead of in LittleFS, and an
empty card is first filled from internal flash (`seedSDCard()` copies `/p`, `/h` and `/m`).

### 4.3 What runs on a headless display

The web UI is the only interface, apart from the machine's own switches, which the controller forwards as button states
(section 2.3). The status event sends `hl: true`, and the web UI then hides the display settings (`WebSocketHandler.cpp`,
`docs/websocket-api.yaml`).

The display joins the saved Wi-Fi in the background (`pollWifiJoin()`); the controller link does not wait for it. After
10 s without a join it opens its access point and tries the saved network again from there: after 15 s, then a minute
after each failed try, or 5 minutes while a client is on the access point. No try starts during a process or an update
(`src/display/util/HomeWifiRetry.h`). Once the network answers it closes the access point, without a restart. When the home Wi-Fi
is lost for a minute, the access point opens again in the same way (`HomeWifiLoss` in the same file).

A joined network can still be of no use: on a disturbed channel the display joins and hears no answers (BENCH
2026-12-30, #624: 0 of 610 pings answered in 10 minutes). So it sends the router an ARP request every 5 s, and any frame
sent to the display alone counts as an answer (`src/display/util/HomeWifiAnswer.h`). With fewer than 9 answers to the
last 36 questions, 3 minutes, the access point opens too (`HomeWifiUse`); this also covers joins that keep breaking off.
Questions during a process or an update do not count. From the access point, a joined network has to answer 8 of at most
10 questions, one a second, before the access point closes; a process or an update holds the questions up. After a join
that fails this, or after such an opening, the next try comes 5 minutes later, so that a phone has time to join.

The drinks UI shows a blue Wi-Fi icon while the access point is open, and a red crossed-out one while the display is on
no Wi-Fi. Without a saved network, or after the 10 s, the display
starts an access point with the SSID `GaggiMate` at `4.4.4.1` (`WIFI_AP_IP` in `Controller.h`; with `GM_AP_NAME_PER_DEVICE`
`GaggiMate-XXXX`, the last 4 hex digits of the MAC address, `fork/display/ApName.h`), in AP and station mode so the setup
wizard can scan for networks. Its WPA2 password is generated at the first start (10 characters) and kept in the
settings. The display prints the SSID, the password and the web UI's address on its serial log, so a headless user can
read the login there; such a log therefore holds a password in plain text and stays out of the repository (AGENTS.md,
hard rule 4).

The access point opens on channel 1, 6 or 11 (`src/display/util/ApChannel.h`; the library's default is always 1), about 10 s
after the join is given up. A scan, 5 s at most, tells which receives least from other networks, and 15 rounds of
measurements, about 5 s, leave out a channel with noise above -85 dBm or out of the range (-115 dBm and below). A channel
comes second when it was loud before, since the start, or when nobody is heard within two channels of it while others are
heard elsewhere: a noise source can pause for longer than a second (BENCH 2026-12-30, #599: -97 dBm on all three, and
nothing of the access point was received on channel 1 a few seconds later). The time that the display waits for the home
Wi-Fi can't be used for measuring, because the join needs the radio. If all are loud, it is the least loud one, and 6 when
nothing tells them apart. While nobody is connected and nothing runs, the display measures its channel every 15 s, and after
two loud results in a row it searches again and moves to a quiet one. A failed try for the home Wi-Fi can leave the access
point on that network's channel (DERIVED); it then goes back to its own.

The scan alone would pick the wrong one. On the owner's wide display the access point was silent on channels 1 and 3, which
looked the emptiest, because a strong source that is not Wi-Fi drowned the other networks there as well (BENCH 2026-12-29,
#595): -72 to -78 dBm, against -92 to -96 on every channel at another place. The driver reported every frame as sent all the
same. The noise comes from an undocumented function and register of the ESP32-S3's radio library
(`src/display/util/ChannelNoise.h`); other chips skip that part.

### 4.4 Boards and flashing

`display-headless` uses the `LilyGo-T-RGB` board definition (16 MB flash, octal PSRAM, `default_16MB.csv`; L-104). That
also fits a generic ESP32-S3 N16R8 (16 MB flash, 8 MB octal PSRAM): `display-headless-n16r8` inherits it unchanged, and
the owner's module runs that build. Only `display-headless-8m` targets another board, the `seeed_xiao_esp32s3` with 8 MB
of flash.

GaggiMate's documentation says its web flasher supports only the suggested parts; other setups need a PlatformIO build
flashed over USB (docs.gaggimate.eu/docs/flashing; L-106; not re-checked on 2026-12-10).

### 4.5 The embedded web UI

The web UI is built into the display firmware image from `src/display/webassets/`, which is git-ignored.
`scripts/build_webui.sh` builds it (npm build, gzip, `scripts/embed_webui.py`). Before every display build the hook
`scripts/embed_webui_pre.py` writes an empty stub if no bundle exists, so a firmware built from a fresh clone links but
serves an empty web UI; the stub's `web_ui.bin` is 1 byte. Run `scripts/build_webui.sh` before building a display env.
The fork's release script refuses an image built with the stub (`fork/scripts/release/release_fork.sh`).

### 4.6 What a headless setup needs

- A controller board running the controller firmware.
- An ESP32-S3 module running a `display-headless*` build, with the web UI bundle built in.
- The 4-wire cable between them: 5 V, TX, RX and GND (J1 on the Gaggiuino board).
- A phone or PC on Wi-Fi for the web UI.
- An SD card, optionally.

## 5. Updates from the web UI

Upstream's display looks for updates in GitHub releases (L-138): `RELEASE_URL` is
`https://github.com/jniebuhr/gaggimate/releases/`, followed by `latest` or `tag/nightly` by the OTA channel setting
(`src/display/plugins/WebUIPlugin.h` and `.cpp`, `lib/OTA/src/GitHubOTA.*`). It checks every 30 minutes
(`UPDATE_CHECK_INTERVAL`), not while a process runs, and offers display and controller updates. An update runs only when
the user starts it in the web UI (`req:ota-start`).

When both are due, the controller goes first: the display downloads `board-firmware.bin`, an ESP32 image, and streams
it to the controller over the link (section 2.5). Then it flashes its own image, `display-firmware.bin`, or
`display-headless-firmware.bin` on a headless build. The matching `*-filesystem.bin` names are still passed to
`GitHubOTA` but no longer downloaded: the web UI is inside the app image, and an update leaves LittleFS, with the
profiles and shots, alone.

A stock headless image assumes upstream's headless PCB: the UART on GPIO43 and 44 and the SD card on 39 to 42. On the
fork's hardware, a stock display update would therefore cut the link until the module was flashed again over USB, and
a controller update cannot succeed (DERIVED; R-17 in the [hazard log](../safety/hazard-log.md)). The fork's module env
changes the path with build flags that leave the stock envs as they are: `GM_OTA_RELEASE_URL` points at the fork's
releases, `GM_OTA_DISPLAY_FIRMWARE` names the module's own image (`display-headless-n16r8-firmware.bin`),
`GM_OTA_NO_CONTROLLER_UPDATE` turns off the controller download, and `GM_OTA_INSTALL_TAG` and `GM_OTA_START_GATE` add
install by tag and a check that the machine is idle. The module brings the BlackPill's controller along itself
(`GM_CONTROLLER_SLOTS`), and keeps a new image of its own only once it runs healthy (`GM_MODULE_ROLLBACK`, section 5.2).
See [firmware-update.md](firmware-update.md) and [releasing.md](../runbooks/releasing.md).

### 5.1 The fork's gate on Update (`GM_OTA_START_GATE`)

The user-facing behaviour is in [releasing.md](../runbooks/releasing.md) section 2.2 (L-195). This section says how `GM_OTA_START_GATE`
works in the module (`display-headless-n16r8` and `display-sim` set it). `WebUIPlugin::handleOTAStart()` calls
`startUpdate()` for a `req:ota-start` without a `tag`, on the AsyncTCP task that handles every WebSocket request.
`startUpdate()` first reserves the update (`takeUpdate()`): it is refused if one is pending or running (`updating`,
`Controller::isUpdating()`; with `GM_OTA_INSTALL_TAG` also an install by tag and `UpdateClaim`, which the controller update
at start holds), and otherwise raises `ota:update:start`. From then on `Controller::isReady()` is false, so
`startProcessLocked()` and `autotune()` start nothing, and `isActive()` (under the process lock) sees every process that
started before. `ota_start_gate::refusal()` (`src/display/core/OtaStartGate.h`) then refuses, in this order, for another
update, a running process (`isActive()`: shot, flush, steam, hot water, grind), `isAutotuning()`, or no update offered
(`ota_start_gate::offered()` over the parts `update()` would install, against `GitHubOTA::isUpdateAvailable(true)` and
`(false)`, the flags `update()` itself goes by). The offer comes last so that the process refusal shows even when nothing
is offered. Refused, the reservation is given back (`ota:update:end`, `UpdateClaim::release()`) and `evt:ota-refused` with
`cp`, `rid` (the request's, if any) and `reason` goes to every client. Otherwise `Controller::onOTAUpdate()`, upstream's
and never called before the fork, runs `activateStandby()`; Brew, Steam or Water with nothing running goes to Standby
too, so the heater's target drops. The main loop downloads as before and gives the reservation back if the update ends
without a restart; the machine then stays in Standby.

Every way an update starts in the module: the web UI's and the Android app's Update and `gm.py update --latest` send
`req:ota-start` without a tag (gated as above); `gm.py update <tag>` sends one with a tag, which has its own gate
(Standby, idle, `UpdateClaim`; `gm_ota::installAllowed()` in `fork/lib/gm_update/src/OtaTag.h`); the controller update at start
(`ControllerSlots::machineIdle()` and the claim); the periodic check (`WebUIPlugin::loop()`) only checks, skips while a
process runs and starts nothing. No other code in the display firmware writes its image (`esp_ota_begin`,
`Update.begin`, `ArduinoOTA`, `ElegantOTA`: only `GitHubOTA`). Left as on upstream: the machine's buttons still work
during the download, so a wake from Standby is possible then.

### 5.2 The fork's rollback of a module image (`GM_MODULE_ROLLBACK`)

Why, and the choices behind it: [ADR 39](../adr/0039-a-new-module-image-is-kept-only-once-healthy.md). The flash has two
app slots, `app0` and `app1` (`default_16MB.csv`), and `otadata` records which one boots and its state. An update writes
the slot that does not run and marks it "new" (`esp_ota_set_boot_partition()` in `GitHubOTA`); at the next start the
bootloader turns "new" into "pending verify" and boots it. If the module restarts while the image is still pending, the
bootloader marks it "aborted" and boots the other slot. On upstream, Arduino's start-up marks the image valid at once
(`initArduino()`); in the module's env `ModuleRollback.cpp` overrides the weak `verifyRollbackLater()` to stop that.

`ModuleRollback` is a display plugin, registered last in `Controller::setup()`. At its setup it reads the running image's
state (`ModuleTrial.h`, `classifyStart()`):

- **Pending verify, with an image in the other slot to go back to:** it writes the trial's record into the preferences
  (namespace `gm_trial`: the version stamp, the first 8 bytes of the image's ELF SHA-256 as hex, the outcome "on trial")
  and starts its task.
- **Pending verify with nothing to go back to** (`esp_ota_check_rollback_is_possible()` false): kept at once.
- **New:** the bootloader did not start it on trial, so it has no rollback; logged, and left so.
- **Valid** (kept before) or **undefined** (written over USB): nothing to do.

The task (`ModTrial`, 4 KB, priority 1, core 1) looks once a second and decides with `trial::decide()`. Healthy is: the
station connected when home Wi-Fi credentials are saved (`WiFi.status()`), else the module's access point up; the web
server started (`webui:server:register`, raised right before `server.begin()`); and the Arduino loop run within the last
5 s (the plugin's `loop()` stamps the time). Healthy at 60 s or later: `esp_ota_mark_app_valid_cancel_rollback()`, outcome
"kept". Not healthy by 180 s: outcome "rolled back" with the first fault, then
`esp_ota_mark_app_invalid_rollback_and_reboot()`, which marks the image invalid and restarts into the other slot. If an
update runs at the deadline (between `ota:update:start` and `ota:update:end`, which the controller update over J1 raises
too), the rollback waits for it to end, for at most 120 s more. If the rollback call fails, the image is kept rather than
left pending, since a pending image refuses every update (`esp_ota_begin()`). A bench build with
`-DGM_MODULE_TRIAL_NEVER_HEALTHY` never passes, to test the rollback.

At every start the plugin also looks at the other slot: if it holds an image that was rolled back ("invalid" or
"aborted"), it logs the slot and, if the record's ELF SHA-256 matches that image, its version and why: "its check failed"
with the fault, or "restarted during its trial" when the record still says "on trial". Everything goes to the serial log
and, prefixed `module image:`, into the log at `/api/controller/log` once that is attached at `controller:link:setup`.

## 6. Drivers and libraries the port relies on

All files named in this section are in `lib/GaggiMateController/src/` unless a path is given.

### 6.1 Libraries

`lib/GaggiMateController/library.json` lists the controller's libraries (L-121): `robtillaart/ADS1X15` (which has both
an ADS1015 and an ADS1115 class), `robtillaart/MAX31855`, GaggiMate's fork of the PSM library
(`https://github.com/gaggimate/PSM.Library.git`), `NayrodPID` (`lib/NayrodPID/`: PID, autotune, pressure controller and
Kalman filters), nanopb, NimBLE-Arduino, ArduinoJson, `lewisxhe/SensorLib` (the XL9555 port expander of the add-on
port), `NanoPbComm` and `overrides` (`lib/overrides/`: local copies of small I2C drivers). The STM32 env leaves out
NimBLE and SensorLib (`lib_ignore`), and the fork's `compat` library supplies stand-ins for what the controller still
includes from them, such as `NoBleServerTransport.h` and `ExtensionIOXL9555.hpp` ([stm32-port.md](stm32-port.md)).

### 6.2 The pressure ADC

`ADSAdc` (`peripherals/ADSAdc.cpp` and `.h`; L-120) runs an ADS1X15 chip at address 0x48 on `Wire1`, with a 400 kHz I2C
clock (`ADC_I2C_CLOCK_HZ`), gain index 0 (+/-6.144 V) and single-shot conversions. A microsecond timer schedules the
conversions per channel at the config's `adcRates`, and `setup()` refuses a total of 0 or more than 570 SPS. Upstream's
chip is the 16-bit ADS1115: data rate code 7 (860 SPS, about 1.16 ms per conversion) and `ADC_STEP = 6.144 / 32767`. The
fork's `-DGM_ADC_ADS1015` selects the 12-bit ADS1015 that the V3 board was designed around: code 3 (920 SPS) and
`ADC_STEP = 6.144 / 2047` ([ADR 7](../adr/0007-patch-adsadc-for-the-ads1015-behind.md)). Without the flag the ADS1115
path is unchanged.

### 6.3 The pressure transducer's range

GaggiMate's documented pressure transducer is 0 to 1.6 MPa, with a 5 V supply and a 0.5 to 4.5 V output
(docs.gaggimate.eu/docs/sourcing-pcb; L-124; not re-checked on 2026-12-10). The code matches it: `PressureSensor`
defaults to a 16 bar range between 0.5 V and 4.5 V, and the display's pressure scaling setting (`ps`, default 16.0)
reaches it through `onPressureScale` and `PressureSensor::setScale()`. A transducer with another range is therefore a
setting, not a hardware change. The owner's machine has the 0 to 1.2 MPa (12 bar) transducer of Gaggiuino's parts list, and the setting is 12 bar
([#196](https://github.com/pvyleta/gaggimate/issues/196), [the board](../hardware/gaggiuino-v3-board.md)).

### 6.4 Pump dimming

`DimmedPump` drives the pump through the PSM library, as `PSM(sense_pin, ssr_pin, 100, FALLING, 1, 4)`: the zero-cross
input, the pump's gate, a range of 100, the falling edge, a divider of 1, and 4 as `interruptMinTimeDiff` (L-122;
argument names from the library's `PSM.h`). Gaggiuino uses the same edge (L-042,
[gaggiuino-v3-board.md](../hardware/gaggiuino-v3-board.md)); its last argument is 6. At `setup()` the pump measures the
zero-cross rate and halves it with `setDivider(2)` when it sees more than 70 per second, that is two edges per mains
cycle. A board without dimming gets a `SimplePump`, a relay switched by software PWM over a 1 s window (on boards with
`ssrPump`) or a 5 s window. On the BlackPill the fork's `WatchedPsm` stands in for the PSM object, for the zero-cross
watchdog (T-71, [faults-and-watchdog.md](faults-and-watchdog.md)).

### 6.5 Thermocouple, switches and scale

The other inputs the V3 board has exist in GaggiMate in the same form (L-123):

- The MAX31855 thermocouple amplifier, read by software SPI on the config's three pins (`Max31855Thermocouple`). The
  hardware SPI bus is left alone because on GaggiMate's boards it would claim GPIO11 to 13, which carry the display UART.
- The brew and steam switches, as `DigitalInput` tasks with `INPUT_PULLUP` and debouncing. The internal pull-up suits
  the V3's dry contacts, which have no external pull-ups.
- The scale: two HX711 load-cell amplifiers on a shared clock pin, with one data pin each (`HardwareScale`; it also runs
  with a single HX711).

### 6.6 The alt relay

On a single-boiler board, `altPin` is a `SimpleRelay` that the display switches as relay index 1 (L-126). The display
switches it on only while a grind process is active and the alt relay function setting (`alt_relay`) is grind, which is
the default (`Controller::updateControl()`, `Settings.h`). The controller switches it off in `stopOutputs()`, so also at
the link-loss stop, and in the thermal shutdown. On the V3 board the alt pin drives SSR2 on J9, so SSR2 stays off during
brew and steam: a load wired to it must be one that may switch with a grind process. Whether anything is wired there on
the owner's machine is open (Q-05).

## 7. Weight targets and the virtual scale

A shot with a weight target (a volumetric shot) needs a weight source (L-141). Upstream's release builds accept a
Bluetooth scale paired with the display, or a hardware scale on the controller (`Controller::isVolumetricAvailable()`
in `src/display/core/Controller.cpp`). Bluetooth scales pair with the display's own radio (the library
`gaggimate/esp-arduino-ble-scales` v1.0.7), so the BlackPill's lack of BLE does not matter.

The stop is predictive (`src/display/core/process/BrewProcess.h`, `predictive.h`). A linear fit over the last 4 s of
weight (`PREDICTIVE_TIME` in `process/Process.h`) gives the current rate; the rate times the learned brew delay is what
will still drip after the stop, clamped to 8 g, and the shot stops that much early. After each shot the delay is adjusted
by the overshoot, and the new value is kept only if it lies between 0 and 4 s.

Builds with `-DNIGHTLY_BUILD` add a virtual scale: the controller's pump flow estimate counts as a weight source
whenever the controller can dim the pump, which the Gaggiuino board can. The estimate is
`DimmedPump::getCoffeeVolume()`, the pressure controller's estimate of the coffee that came out. The controller sends it
with its sensor data only while the valve is open, and only on boards with both pressure and dimming
(`GaggiMateController::sendSensorData()`); the STM32 build does the same, so no controller change is needed. With the
flag, a Bluetooth or hardware scale that stops reporting during a shot also hands over to the estimate, which continues
from the scale's last weight. `NIGHTLY_BUILD` gates nothing else in `src/` or `lib/`: six blocks in `Controller.cpp`
and `Controller.h`. Upstream sets it only in its nightly CI (`.github/workflows/build-nightly.yml`).
`display-headless-n16r8` sets it, so the owner's machine, which has no scale, can brew to a weight
([ADR 12](../adr/0012-weight-targets-without-a-scale-upstream.md)). How accurate the estimate is on that machine is
UNVERIFIED.

## 8. Prior art

A search on 2026-12-05 found nobody running GaggiMate on a Gaggiuino board (L-132). It covered upstream's GitHub issues
(read with `gh`) and GaggiMate's documentation pages, which were read through a summarising fetch tool and mention no
Gaggiuino (UNVERIFIED); Discord, Reddit and home-barista were not searched.

The closest is upstream issue [#119](https://github.com/jniebuhr/gaggimate/issues/119), "Gaggia - GCP Gaggiuino V3 (or
lower)", opened 2025-02-26 and closed 2026-01-20. The maintainer replied that "The wiring and connecting components are
similar, you can drop in the GaggiMate PCB and Screen", and that he was not sure he should write a conversion guide. The
reporter ordered a GaggiMate Pro PCB and a screen and reused the sensors and the switch wiring. That replaces the
controller board; the fork keeps the Gaggiuino board and replaces only the firmware.

Another fork of GaggiMate, `David-Huynh/gaggiuino-gaggimate`, also builds the controller for the BlackPill with the same
V3 pin map, but it is not a drop-in for this fork (L-156).
