---
title: Install MateUino, GaggiMate firmware for Gaggiuino hardware
---

# Install MateUino: GaggiMate firmware for Gaggiuino hardware

**MateUino** is [GaggiMate](https://github.com/jniebuhr/gaggimate) firmware for Gaggiuino hardware, from the fork
[pvyleta/gaggimate](https://github.com/pvyleta/gaggimate). This guide puts it on a machine that runs Gaggiuino on the
**Gaggiuino PCB v3**. It is a pure software swap: no wire,
cable, sensor or board changes. You flash the BlackPill once over an ST-Link, flash an ESP32-S3 module once over USB, and
from then on both boards update together over Wi-Fi.

> **Experimental, and your machine switches mains.** The fork runs daily on one Gaggia Classic. Do every flashing step
> with the machine **unplugged at the wall**, and unplug every USB cable from the boards before mains goes back on. You
> are responsible for your machine.

## What you get

- GaggiMate's web UI over Wi-Fi: profiles, shot history, pressure and temperature graphs, steam and hot water, PID
  autotune.
- Updates of both boards from the web UI: the module downloads a release from this fork and passes the controller on to
  the BlackPill over the J1 cable. A BlackPill update that does not come up healthy is reverted by itself.
- The fork's additions, such as a kitchen-scale calibration of the shot weight estimate for machines without a scale.
- The safety stops: the heater and pump stop on an over-temperature or a failing thermocouple, if the module stops
  talking to the controller, and if the pump loses its mains zero-cross signal.

What does not work, or is untested:

| | |
|---|---|
| The GaggiMate phone app from the store | Basic functions work, but it does not show the fork's additions (such as the kitchen-scale calibration). An Android app of the fork's own, which shows them and installs beside the store app, will come with a future release (as an APK on the [releases page](https://github.com/pvyleta/gaggimate/releases); not yet tried on a phone) |
| SD card | Not used: profiles and shots are kept in the module's own flash |
| A load-cell scale on J8 | Not supported |
| Bluetooth scales | Untested |
| The Nextion screen | Not supported: the module replaces it, and you use your phone or PC instead |

## Compatible hardware

| Part | Works | Notes |
|---|---|---|
| **Gaggiuino PCB v3** (GaggiaBoard V3) with a socketed **STM32F411CE BlackPill** | Tested | The BlackPill needs a 25 MHz crystal, as the Gaggiuino-era boards have. An STM32F401 BlackPill is not supported |
| Gaggiuino PCB v3.1 | Expected to work, untested | The STM32F411 must be reachable over its SWD pins (SWDIO, SWCLK, GND, 3.3 V) |
| Gaggiuino PCB v4 and later | No | Different pins and connectors |
| Any **ESP32-S3 N16R8** development board (16 MB flash, 8 MB octal PSRAM) | Tested on a generic 44-pin board with two USB-C ports | This is the module that replaces the screen. A board with less flash or PSRAM will not run the image |
| Gaggiuino's official headless module (E177) | No | Its flash is encrypted for Gaggiuino's image |
| Machine | Tested on a **Gaggia Classic** (1991 to 2014) with the standard Gaggiuino install | Other machines Gaggiuino supports should work if GaggiMate has a profile for them; untested |

The sensors and outputs are the ones of a standard Gaggiuino install: a K-type thermocouple on J4, the pressure
transducer on J6, the brew and steam switches on J7, the heater SSR on J9, the pump on J12 and the brew valve on J13.

## What you need

- An **ST-Link V2** (a cheap clone is fine) and four female-to-female jumper wires.
- A USB-C data cable for the ESP32-S3 module.
- A PC with **Chrome or Edge** (for the browser flasher), and:
  - Windows: [Zadig](https://zadig.akeo.ie/) and [xPack OpenOCD](https://github.com/xpack-dev-tools/openocd-xpack/releases)
  - Linux: `openocd` from your package manager; macOS: `brew install open-ocd`
- From the [latest release](https://github.com/pvyleta/gaggimate/releases/latest):
  `controller-stm32-blackpill-bootloader.bin` and `controller-stm32-blackpill-slot-a.bin`.

## Wiring

Nothing changes on the board. The module sits on the **J1** cable that used to go to the screen (or to Gaggiuino's
headless module):

| J1 pin on the PCB | Signal | ESP32-S3 module pin | Wire in the picture |
|---|---|---|---|
| 1 | 5 V | 5Vin (5V) | red |
| 2 | UART RX of the STM32 (PA3) | **GPIO17** (module transmits) | blue |
| 3 | UART TX of the STM32 (PA2) | **GPIO18** (module receives) | yellow |
| 4 | GND | GND | black |

Check by **pin, not by colour**: pre-made cables sometimes have the blue and yellow wires swapped. The module is powered
from J1 and starts with the board.

![The J1 cable on an ESP32-S3 N16R8 module, with the SD card reader the Gaggiuino headless build used](assets/j1-wiring.png)

*The fork author's module as wired for Gaggiuino's headless firmware
([build log](https://github.com/a4vgx7b2M/gaggiuino-esp32-loader/issues/22)), and GaggiMate runs on it unchanged. Only
the J1 connector (bottom left: 5 V, GPIO18, GPIO17, GND) matters. The micro SD reader is left over from Gaggiuino:
GaggiMate does not use it, so you can leave it out.*

<details markdown="1">
<summary>The BlackPill's pins, for reference</summary>

| Signal | STM32 pin | Connector |
|---|---|---|
| Heater SSR | PA15 | J9 SSR1 |
| SSR2 (optional grinder relay) | PA8 | J9 SSR2 |
| Pump (triac) | PA1 | J12 |
| Mains zero-cross | PA0 | (on the board) |
| Brew valve | PC13 | J13 |
| Pressure ADC (I2C) SCL / SDA | PB6 / PB7 | J6 |
| Thermocouple amplifier SCK / MISO / CS | PA5 / PB4 / PA6 | J4 |
| Brew switch / steam switch | PC14 / PC15 | J7 |
| Link to the module (USART2) RX / TX | PA3 / PA2 | J1 |
| SWD for the ST-Link | PA13 (SWDIO) / PA14 (SWCLK) | the BlackPill's 4-pin header |

These are the same pins Gaggiuino uses.

</details>

## Step 1: flash the BlackPill over the ST-Link

*New, untested on a real board yet:* the [browser flasher for the BlackPill](blackpill.md) does the same as the
OpenOCD line below from Chrome or Edge, with the same wiring and driver. If it stops with an error, use OpenOCD.

1. **Unplug the machine at the wall** and open it so you can reach the BlackPill. It stays in its socket.
2. Wire the ST-Link to the BlackPill's 4-pin SWD header at the end opposite its USB-C: **3V3 to 3.3V, DIO to SWDIO,
   CLK to SWCLK, GND to GND**. Plug the ST-Link into the PC. It powers the board on its own.
3. Windows only, once: open Zadig, choose *Options > List All Devices*, pick **STM32 STLink**, choose **WinUSB** and
   click *Install Driver* (or *Replace Driver*). Without this, OpenOCD reports "open failed".
4. In the folder with the two `.bin` files, run (one line):

   ```
   openocd -f interface/stlink.cfg -f target/stm32f4x.cfg -c "init; reset halt; stm32f4x mass_erase 0; flash write_image controller-stm32-blackpill-bootloader.bin 0x08000000 bin; verify_image controller-stm32-blackpill-bootloader.bin 0x08000000 bin; flash write_image controller-stm32-blackpill-slot-a.bin 0x08004000 bin; verify_image controller-stm32-blackpill-slot-a.bin 0x08004000 bin; reset run; shutdown"
   ```

   This erases Gaggiuino from the whole chip, writes the fork's bootloader at `0x08000000` and the controller at
   `0x08004000`, and checks both. It should end with two `verified` lines. On Windows, run `openocd.exe` from the xPack
   folder's `bin`, or add that folder to PATH.

5. Unplug the ST-Link. Without the module, the controller waits with all outputs off; that is expected.

The ST-Link is needed only this once. Later controller updates arrive through the module.

*Untested alternatives:* STM32CubeProgrammer over the ST-Link (with ST's own driver instead of Zadig), or USB flashing
(DFU) on the BlackPill's own USB-C (hold BOOT0, tap NRST). Both should be able to write the same two files at the same
addresses after a full erase, but nobody has tried them with this fork.

## Step 2: flash the ESP32-S3 module from the browser

1. The machine stays unplugged. Connect the module's USB-C to the PC. If the board has two ports, use the one marked
   **COM** or **UART**. The J1 cable may stay connected.
2. Click the button below in Chrome or Edge, pick the module's port, and choose **Install**. Allow it to erase the
   device: that removes Gaggiuino's old settings.

<script type="module" src="https://unpkg.com/esp-web-tools@10/dist/web/install-button.js?module"></script>
<esp-web-install-button manifest="firmware/manifest.json">
  <button slot="activate">Install GaggiMate on the module</button>
  <span slot="unsupported">Your browser cannot flash over USB. Use Chrome or Edge on a PC.</span>
  <span slot="not-allowed">Open this page over https to flash.</span>
</esp-web-install-button>

If the port does not appear, or the install cannot connect: hold the module's **BOOT** button, tap **RST** (or replug
the cable), release BOOT, and try again. No browser? Download `display-headless-n16r8-factory.bin` from the
[latest release](https://github.com/pvyleta/gaggimate/releases/latest) and write it at `0x0` with
`esptool --chip esp32s3 write_flash 0x0 display-headless-n16r8-factory.bin` after `esptool --chip esp32s3 erase_flash`.

## Step 3: first start and Wi-Fi

1. After the install, choose **Logs & Console** in the flasher, and press the module's RST button. The log shows a block
   *WiFi Access Point started* with the **SSID `GaggiMate`** and its **password**. Note the password.
2. Unplug the module's USB-C. Close the machine, then plug it in at the wall and switch it on.
3. At each start the module checks the BlackPill's controller against the one it carries. After step 1 they match, so
   nothing is installed, but the machine stays in Standby until the check is done (up to a minute).
4. Connect your phone or PC to the Wi-Fi `GaggiMate` with that password and open **http://4.4.4.1/**. The setup wizard
   opens:
   - **Machine:** pick your machine (for a Classic: *Gaggia Classic (1991–2014)*).
   - **Testing:** a short heater test and a pump test. Fill the tank, remove the portafilter and put a cup under the
     group head: hot water comes out.
   - **Wi-Fi:** your home network. The module restarts and joins it, and from then on is at **http://gaggimate.local/**.
5. In the settings, check:
   - **Pressure Sensor Rating:** your transducer's (Gaggiuino kits use a 1.2 MPa one: **12 bar**),
   - **Alt Relay / SSR2 Function:** *None*, unless you wired something to SSR2.
6. Run the **PID Autotune** once, with water in the tank.

## Updates

New releases appear in the web UI's update settings and install with one click, over Wi-Fi, for both boards. The machine
goes to Standby for the update. Releases are listed on the
[releases page](https://github.com/pvyleta/gaggimate/releases); the ones named `-g<hash>` are test builds and are never
offered.

## Going back to Gaggiuino

See [Going back to Gaggiuino](going-back.md).

## More

- The fork's [README](https://github.com/pvyleta/gaggimate/blob/master/fork/README.md) and
  [documentation](https://github.com/pvyleta/gaggimate/tree/master/fork/docs), including the
  [board](https://github.com/pvyleta/gaggimate/blob/master/fork/docs/hardware/gaggiuino-v3-board.md) and
  [module](https://github.com/pvyleta/gaggimate/blob/master/fork/docs/hardware/module.md) in full detail.
- Problems and questions: [issues](https://github.com/pvyleta/gaggimate/issues).
- GaggiMate is by [jniebuhr](https://github.com/jniebuhr/gaggimate) and its contributors, licensed
  [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/). Gaggiuino and its PCB are by the
  [Gaggiuino project](https://github.com/Zer0-bit/gaggiuino). This fork is not affiliated with either.
