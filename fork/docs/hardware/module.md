# The ESP32-S3 N16R8 headless module

The fork's display board: the owner's generic ESP32-S3 N16R8 module on the Gaggiuino board's J1 connector, which runs
GaggiMate's display firmware without a screen. This page says what the module is, how it is wired and powered, how it is
flashed and updated, and what is still open about it. It is for anyone working on the module's firmware or asking the
owner to do something with it; the firmware itself is in [gaggimate.md](../architecture/gaggimate.md) section 4 and
[overview.md](../architecture/overview.md) section 3.2. The [wide touch display](wide-display.md) will take its place on J1.

## 1. What it is

The module is a generic ESP32-S3 development board with an ESP32-S3-WROOM-1 N16R8 (16 MB of flash, 8 MB of octal PSRAM),
44 pins and two USB-C ports. It is not Gaggiuino's official headless board (section 2). Before the fork it ran Gaggiuino's
headless firmware, installed with a third-party loader, together with a separate micro SD reader; the owner's build log is
issue #22 of that loader ([sources.md](sources.md)), and what it established is recorded under L-135 in the
[lab notebook](../lab-notebook/2026-12-05.md). The fork reuses the module and its wiring as they are
([ADR 10](../adr/0010-display-the-owner-generic-esp32-s3.md), [ADR 11](../adr/0011-goal-a-drop-in-software-swap.md)).

Read from the chip with esptool (BENCH, L-157): an ESP32-S3 (QFN56) revision v0.2, with 8 MB of PSRAM in the package and
16 MB of quad flash. Secure Boot and flash encryption are off (`SPI_BOOT_CRYPT_CNT` 0, all six key blocks empty), so the
loader's warning that official modules refuse an unencrypted image (section 2) does not apply to this one.

No backup of the module's Gaggiuino image exists: the owner skipped it, and the flash was erased before GaggiMate was first
written. Going back to Gaggiuino means installing the loader again ([rollback.md](../runbooks/rollback.md)).

## 2. Gaggiuino's headless module, and why both ends change together

Gaggiuino's Gen 3 "headless" option is an ESP32 module that plugs into J1 in place of the screen, with the same JST-PH
cable, serves Gaggiuino's web UI over Wi-Fi and runs two images, `ui-headless.bin` and `ui-web.bin`. The official one is
the E177 PCB ("Headless E177 PCB & cable"), and Gaggiuino's docs say that ESP32 systems "must be enabled by official
suppliers" (VERIFIED, doc text). The docs also warn that the blue and yellow wires of pre-made cables may be swapped
against the schematics: "verify connection points, not just color". The E177's internals and GPIOs were not seen
(UNVERIFIED).

The third-party loader `a4vgx7b2M/gaggiuino-esp32-loader`, not affiliated with Gaggiuino, says in its README that headless
"should work on any ESP32-S3-N16R8 module" and lists the screen's UART as GPIO17 to PA3 and GPIO18 to PA2; for headless it
says only "similar", with no pin table (VERIFIED, README text). It also says that official modules have flash-encryption
keys burned in and will not boot an unencrypted image (UNVERIFIED; not so on this module, section 1).

Gaggiuino's ESP32 source is not public (L-043, [gaggiuino-v3-board.md](gaggiuino-v3-board.md)). Its link between the STM32
and the ESP32 uses nanopb, but its framing and schema were not seen, so the fork assumes it is not compatible with
GaggiMate's protocol ([gaggimate.md](../architecture/gaggimate.md) section 2): the BlackPill and the module change firmware
together, never one alone.

Sources: Gaggiuino's docs repository (`docs/guides/interface-headless.md`, `guides-stm32/pcb-guide.md`,
`guides-stm32/mcu-flashing.md`) and the loader's README ([sources.md](sources.md)).

## 3. Wiring

### 3.1 The J1 cable

The module sits on the J1 cable from the Gaggiuino install, unchanged. In the owner's build log the cable ends in a JST XH
connector, "the same as the original Gen2 Nextion screen" (L-135); at the module its four wires are loose on the board's
pins (the owner, 2026-12-08).

| J1 pin on the board | Signal | Module pin | Wire at the module (owner's diagram) | Role at the module |
|---|---|---|---|---|
| 1 | 5 V | 5Vin | red | Power (section 4) |
| 2 | UART2_RX (PA3) | GPIO17 | blue | TX |
| 3 | UART2_TX (PA2) | GPIO18 | yellow | RX |
| 4 | GND | GND | black | Ground |

The J1 pins are from the board's schematic ([gaggiuino-v3-board.md](gaggiuino-v3-board.md)); the module pins and wire
colours are from the Cirkit diagram in the owner's loader issue (VERIFIED, L-135). That GPIO17 is the module's TX is
DERIVED from the loader README, which pairs GPIO17 with PA3, the STM32's receive line. It holds on the machine: GaggiMate's
first boot on the module logged `Controller link on UART rx=18 tx=17 @ 460800 baud` and had the link up about 2.7 s after
boot (BENCH, L-157). Check the wiring by pin, not by wire colour (section 2).

The module drives the link with `Serial1` at 460800 baud (`GaggiMateClient::enableUart()`, `gm_uart::DEFAULT_BAUD`).
The BlackPill has no BLE, so the UART is the only link. Frames, channels and keepalives:
[overview.md](../architecture/overview.md) section 4 and [gaggimate.md](../architecture/gaggimate.md) section 2.2.

GaggiMate's own headless PCB has the UART on GPIO43 (TX) and GPIO44 (RX). On this module those pins carry UART0, the boot
console, to the CH343 USB chip (DERIVED: the module's log comes out there, section 5.2), and the J1 wires are on 17 and 18.
A stock headless image therefore cannot reach the BlackPill (R-17 in the [hazard log](../safety/hazard-log.md);
[gaggimate.md](../architecture/gaggimate.md) section 5).

### 3.2 The SD card breakout

A micro SD reader without a regulator, an SPI-mode breakout with 10 kohm resistors, is wired to the module as follows (the
owner's diagram, L-135):

| Wire | Module pin | Role in SPI mode | Role in GaggiMate's 1-bit SD_MMC mode |
|---|---|---|---|
| purple | GPIO10 | CS | D3, held high |
| dark blue | GPIO11 | MOSI | CMD |
| yellow | GPIO12 | SCK | CLK |
| green | GPIO13 | MISO | D0 |
| red | 3V3 | Supply | |
| black | GND | Ground | |

The diagram does not label the breakout's pads. The SPI roles come from the screen the loader issue cites
(ESP32-8048S043), whose layout two other pages confirm (UNVERIFIED for the pads). With Gaggiuino the card worked, though a
shot had to last at least 15 s to be saved (the owner, L-135).

GaggiMate reads the card through `SD_MMC` in 1-bit mode (`HeadlessDriver::installSDCard()`): D3 is driven high as chip
select, then `SD_MMC.setPins(12, 11, 13)` takes CLK, CMD and D0. On this module the card does not start: with a card in
the reader, the first boot logged `sdmmc_init_ocr: send_op_cond (1) returned 0x107` (BENCH, L-157), and the owner reports
past cabling trouble with this reader. Whether 1-bit SD_MMC can read this breakout at all is UNVERIFIED. Profiles and shot
history are therefore kept in LittleFS on the module's flash, which works. Reading the card in SPI mode, behind a flag in
the module's env only, is shelved ([#113](https://github.com/pvyleta/gaggimate/issues/113); R-19 in the
[hazard log](../safety/hazard-log.md), not a hazard).

### 3.3 The pins in the firmware

`HeadlessDriver.h` (`src/display/drivers/`) reads every pin from a build flag whose default is GaggiMate's headless PCB, so
the stock envs are unchanged; `env:display-headless-n16r8` in `fork/platformio.ini` sets the module's pins.

| Flag | Default (GaggiMate's headless PCB) | This module |
|---|---|---|
| `GM_HEADLESS_UART_TX_PIN` | 43 | 17 |
| `GM_HEADLESS_UART_RX_PIN` | 44 | 18 |
| `GM_HEADLESS_SD_CLK_PIN` | 40 | 12 |
| `GM_HEADLESS_SD_CMD_PIN` | 41 | 11 |
| `GM_HEADLESS_SD_D0_PIN` | 39 | 13 |
| `GM_HEADLESS_SD_D3_PIN` | 42 | 10 |

`HeadlessDriver::init()` holds the TX pin high from boot until the UART takes it over, so the BlackPill's receiver sees an
idle line. More on the driver: [gaggimate.md](../architecture/gaggimate.md) section 4.2.

## 4. Power

The module takes its 5 V from J1 pin 1 on its 5Vin pin (section 3.1). That rail comes from the Gaggiuino board's own
supply, PSU1 (an IRM-10-5), so the module is on whenever the board is and starts together with the BlackPill at a power-on
(DERIVED). Where the board's mains comes from: [modded-classic.md](modded-classic.md).

The module is flashed over USB only with the machine unplugged at the wall, and its USB-C comes out before mains goes back
on ([releasing.md](../runbooks/releasing.md)). J1 may stay connected while the machine is
unplugged: the owner keeps it connected, and the module has been flashed that way on the machine with no harm (BENCH,
L-167, L-171). Many development boards join their USB 5 V to their 5 V pin; whether this one does, and so feeds the
Gaggiuino board's 5 V rail from the PC through J1, is not recorded (UNVERIFIED).

## 5. Firmware, flashing and updates

### 5.1 The build

The module runs `env:display-headless-n16r8`: upstream's `display-headless` with the module's pins (section 3.3) and the
fork's features behind build flags, listed in [overview.md](../architecture/overview.md) section 3.2. It inherits upstream's
`LilyGo-T-RGB` board definition (16 MB flash, octal PSRAM, `default_16MB.csv`), which fits an N16R8 unchanged
([gaggimate.md](../architecture/gaggimate.md) section 4.4). Its two app partitions take 6.25 MB each, and the image, with
the web UI and both controller builds inside, is about 3.4 MB ([firmware-update.md](../architecture/firmware-update.md)
section 2). Before building it, run `scripts/build_webui.sh`, without which
the module serves an empty web UI, and `fork/scripts/build/build_controller_images.sh`, without which it carries no
controller build to update the BlackPill with.

A flash needs no filesystem image: `LittleFS.begin(true, ...)` in `Controller::setup()` formats the filesystem on the first
mount, and the web UI is inside the app image (BENCH, L-157).

### 5.2 Its USB port and log

One of the two USB-C ports goes through a CH343 USB-serial chip. It shows up as a COM port with no extra driver (COM3 on
the owner's PC; [environment.md](../development/environment.md)) and carries both flashing and the module's log, at
115200 baud with `ESP_LOG` included, although the build sets `ARDUINO_USB_CDC_ON_BOOT=1` (BENCH, L-157). The other USB-C
port is not used.

- The home Wi-Fi can be set over this port with **Change Wi-Fi** on the site's flash page: builds with `GM_IMPROV_UART0`
  answer Improv there (UNVERIFIED, from the code; [#356](https://github.com/pvyleta/gaggimate/issues/356)).
- Always pass `--upload-port COM3`, or PlatformIO may pick the BlackPill's port.
- PlatformIO's esptool needs Python packages that it does not bring along
  ([troubleshooting.md](../development/troubleshooting.md), L-160).
- `fork/scripts/bench/esp_log.py` reads the log; `esp_hold_reset.py` holds the module in reset for a link-loss test
  ([fork/scripts/bench/README.md](../../scripts/bench/README.md)). Neither is a way to restart the module: power-cycle it.
  Once `esp_hold_reset.py` left the module unreachable for 2 minutes, and opening the port with `esp_log.py --no-reset`
  reset it anyway (BENCH, 2026-12-09, [lab notebook](../lab-notebook/2026-12-09.md)).
- The first boot's log prints the access point's password in plain text (section 6). Keep such logs outside the repo
  (AGENTS.md, hard rule 4).

### 5.3 Updates

- **Over Wi-Fi**, the normal way: the fork's releases, from Update in the web UI or the app, or a release or test build by
  its tag with `python fork/scripts/bench/gm.py update <tag>` ([ADR 17](../adr/0017-the-module-updates-over-wi-fi.md),
  [releasing.md](../runbooks/releasing.md)). Who may install what: AGENTS.md, hard rule 5.
- **The BlackPill comes along.** At each start the module brings the BlackPill to the controller build it carries, over J1
  ([firmware-update.md](../architecture/firmware-update.md) section 8).
- **Over USB**, the fallback, with the machine unplugged at the wall: [releasing.md](../runbooks/releasing.md) section 7.5.
- **Rollback.** A new image runs on trial and is kept only once it is on its network with its web server up, after a
  minute; otherwise, or if the module restarts before then, the previous image comes back by itself
  ([ADR 39](../adr/0039-a-new-module-image-is-kept-only-once-healthy.md),
  [gaggimate.md](../architecture/gaggimate.md) section 5.2). Seen on the machine with test builds (BENCH, mains
  unplugged, 2026-12-11, [#148](https://github.com/pvyleta/gaggimate/issues/148)): a healthy build kept, and a build
  restarted during its trial or never healthy rolled back. The module runs the bootloader of the framework package,
  which was built with rollback on (VERIFIED by disassembly, 2026-12-11; that the module holds it is DERIVED from the
  USB flash with PlatformIO). Releases made before it keep a new image at once; the first image with it is checked
  already when one of them installs it. USB is still needed when both images are bad, or when one fails only after its
  first minute.
- **Back to Gaggiuino:** [rollback.md](../runbooks/rollback.md).

## 6. On the network

The module joins the saved Wi-Fi network and answers at `gaggimate.local` (mDNS; the name is the `mdnsName` setting,
default `gaggimate`). It serves the web UI, the API, the WebSocket at `/ws` and, in `GM_REMOTE_LOG` builds, the BlackPill's
log ([remote-log.md](../architecture/remote-log.md)). `fork/scripts/bench/gm.py` drives it like the web UI does.

When it cannot join within 30 s of a start, it opens its own access point at 4.4.4.1. The name is `GaggiMate-` and the
last 4 hex digits of its MAC address, and the password is generated at the first start
([gaggimate.md](../architecture/gaggimate.md) section 4.3). It opens the access point only at a start and does not try the
home network again until the next start or until its Wi-Fi settings are saved
([#217](https://github.com/pvyleta/gaggimate/issues/217); L-212 in the [lab notebook](../lab-notebook/2026-12-09.md)).

`/api/settings` and the first boot's serial log hold passwords in plain text: never copy them into the repo or a reply.

## 7. Open

- The module restarted three times by itself after the first start on mains of the first release, cause unknown
  (L-180, [#149](https://github.com/pvyleta/gaggimate/issues/149)). At each start it now notes its reset reason, and a
  core dump if there is one, in the log it serves at `/api/controller/log` (`ControllerLog.cpp`, `ModuleResetReport.h`).
- After falling back to its access point the module never tries the home Wi-Fi again
  ([#217](https://github.com/pvyleta/gaggimate/issues/217)).
- The SD card is shelved ([#113](https://github.com/pvyleta/gaggimate/issues/113)).
- Whether the module's USB 5 V reaches its 5V pin (section 4).
