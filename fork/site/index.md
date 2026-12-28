---
title: Install MateUino, GaggiMate firmware for Gaggiuino hardware
---

# Install MateUino: GaggiMate firmware for Gaggiuino hardware

> **Tip:** the easiest way through this guide is with [Claude Code](https://claude.com/claude-code) or a similar AI
> coding tool. Give it this page's address and let it run the commands and read the logs with you.

This puts [GaggiMate](https://github.com/jniebuhr/gaggimate) (fork:
[pvyleta/gaggimate](https://github.com/pvyleta/gaggimate)) on a Gaggiuino PCB v3 without changing a wire. You flash the
BlackPill once over an ST-Link and the ESP32-S3 module once over USB. After that, both update over Wi-Fi.

Do every flashing step with the machine **unplugged at the wall**.

## Hardware

| Part | Works | Notes |
|---|---|---|
| **Gaggiuino PCB v3** with an **STM32F411CE BlackPill** (25 MHz crystal) | Tested | An STM32F401 BlackPill is not supported |
| Gaggiuino PCB v3.1 | Expected, untested | Needs the STM32F411's SWD pins (SWDIO, SWCLK, GND, 3.3 V) |
| Gaggiuino PCB v4 | No | A different board: an STM32U585 soldered on instead of the BlackPill, SWD on J27. Needs a port, [#336](https://github.com/pvyleta/gaggimate/issues/336) |
| **ESP32-S3 N16R8** board (16 MB flash, 8 MB PSRAM) | Tested on a generic 44-pin board with two USB-C ports | Less flash or PSRAM will not run the image |
| Gaggiuino's official headless module (E177) | No | Its flash is encrypted |
| Machine | Tested on a Gaggia Classic (1991 to 2014) | Others with a GaggiMate profile should work |

Sensors and outputs are a standard Gaggiuino install: thermocouple on J4, pressure transducer on J6, switches on J7,
heater SSR on J9, pump on J12, brew valve on J13. A load-cell scale on J8 is not supported.

You also need an **ST-Link V2** (a clone is fine) with four female-to-female jumper wires, a USB-C data cable, and a PC
with **Chrome or Edge**.

## Wiring

The module goes on the existing **J1** cable:

| J1 pin | Signal | ESP32-S3 pin | Wire in the picture |
|---|---|---|---|
| 1 | 5 V | 5Vin | red |
| 2 | STM32 RX (PA3) | **GPIO17** | blue |
| 3 | STM32 TX (PA2) | **GPIO18** | yellow |
| 4 | GND | GND | black |

Check by **pin, not colour**: pre-made cables sometimes swap blue and yellow.

![The J1 cable on an ESP32-S3 N16R8 module](assets/j1-wiring.png)

*Only the J1 connector (bottom left: 5 V, GPIO18, GPIO17, GND) matters. The micro SD reader is not used and can be left
out. ([build log](https://github.com/a4vgx7b2M/gaggiuino-esp32-loader/issues/22))*

<details markdown="1">
<summary>The BlackPill's pins, for reference</summary>

| Signal | STM32 pin | Connector |
|---|---|---|
| Heater SSR | PA15 | J9 SSR1 |
| SSR2 (optional) | PA8 | J9 SSR2 |
| Pump (triac) | PA1 | J12 |
| Mains zero-cross | PA0 | (on the board) |
| Brew valve | PC13 | J13 |
| Pressure ADC (I2C) SCL / SDA | PB6 / PB7 | J6 |
| Thermocouple SCK / MISO / CS | PA5 / PB4 / PA6 | J4 |
| Brew / steam switch | PC14 / PC15 | J7 |
| Link to the module (USART2) RX / TX | PA3 / PA2 | J1 |
| SWD | PA13 (SWDIO) / PA14 (SWCLK) | 4-pin header |

The same pins as Gaggiuino.

</details>

## Step 1: flash the BlackPill

1. Unplug the machine and open it. The BlackPill stays in its socket.
2. Wire the ST-Link to the BlackPill's 4-pin SWD header: **3V3 to 3.3V, DIO to SWDIO, CLK to SWCLK, GND to GND**. Plug
   the ST-Link into the PC.
3. Once per PC, let programs reach the ST-Link (details on the [flasher's page](blackpill.md#the-usb-driver)):
   - **Windows:** in [Zadig](https://zadig.akeo.ie/), *Options > List All Devices*, pick **STM32 STLink**, choose
     **WinUSB**, *Install Driver*.
   - **Linux:** install the `stlink-tools` or `openocd` package for its udev rule, then replug the ST-Link.
   - **macOS:** nothing to do.
4. Flash with the **[browser flasher](blackpill.md)** in Chrome or Edge. If it cannot be used, the fallback is
   OpenOCD ([xPack build](https://github.com/xpack-dev-tools/openocd-xpack/releases) on Windows, `openocd` package on
   Linux, `brew install open-ocd` on macOS) with the two `controller-stm32-blackpill-*.bin` files from the
   [latest release](https://github.com/pvyleta/gaggimate/releases/latest), in their folder:

   ```
   openocd -f interface/stlink.cfg -f target/stm32f4x.cfg -c "init; reset halt; stm32f4x mass_erase 0; flash write_image controller-stm32-blackpill-bootloader.bin 0x08000000 bin; verify_image controller-stm32-blackpill-bootloader.bin 0x08000000 bin; flash write_image controller-stm32-blackpill-slot-a.bin 0x08004000 bin; verify_image controller-stm32-blackpill-slot-a.bin 0x08004000 bin; reset run; shutdown"
   ```

   It should end with two `verified` lines.
5. Unplug the ST-Link. Later controller updates come through the module.

STM32CubeProgrammer, or USB (DFU) on the BlackPill's own USB-C, should also work with the same files and addresses
after a full erase, but are untested.

## Step 2: flash the ESP32-S3 module

1. Connect the module's USB-C to the PC (on a two-port board, the one marked **COM** or **UART**).
2. Click the button, pick the port, choose **Install** and allow the erase.

<script type="module" src="https://unpkg.com/esp-web-tools@10.5.2/dist/web/install-button.js?module"></script>
<esp-web-install-button manifest="firmware/manifest.json">
  <button slot="activate">Install GaggiMate on the module</button>
  <span slot="unsupported">Your browser cannot flash over USB. Use Chrome or Edge on a PC.</span>
  <span slot="not-allowed">Open this page over https to flash.</span>
</esp-web-install-button>

If it cannot connect, hold **BOOT**, tap **RST**, release BOOT and try again. Without the browser:
`esptool --chip esp32s3 erase_flash`, then
`esptool --chip esp32s3 write_flash 0x0 display-headless-n16r8-factory.bin` (from the
[latest release](https://github.com/pvyleta/gaggimate/releases/latest)).

## Step 3: first start

With the module still on USB, click the button, pick the port and note the name and password of the module's Wi-Fi.

<div id="wfp" markdown="0">
  <p><button id="wfp-start">Show the Wi-Fi password</button></p>
  <p id="wfp-found" hidden>Wi-Fi <code id="wfp-ssid"></code>, password <code id="wfp-password"></code>
    <button id="wfp-copy">Copy</button></p>
  <p id="wfp-status" role="status"></p>
  <p id="wfp-unsupported" hidden>Your browser cannot read the USB port. Use Chrome or Edge on a PC.</p>
</div>
<style>
  #wfp-password { font-size: 1.2em; white-space: pre-wrap; user-select: all; }
  #wfp-status:empty { display: none; }
</style>
<script type="module" src="module/wifi-password.js"></script>

1. Unplug the USB-C, close the machine, plug it in and switch it on. It stays in Standby for up to a minute while the
   module checks the controller.
2. Join the module's Wi-Fi and open **http://4.4.4.1/**. The wizard asks for the machine, runs a heater and pump test
   (fill the tank, remove the portafilter, cup under the group) and joins your Wi-Fi. Then the machine is at
   **http://gaggimate.local/**.
3. In the settings, set **Pressure Sensor Rating** to your transducer (Gaggiuino kits: **12 bar**) and **Alt Relay / SSR2
   Function** to *None*.
4. Put the machine in **Standby** and wait a minute: the boiler must not be heating. Then run **PID Autotune** once, with
   water in the tank.

If the module later cannot join your Wi-Fi, it opens its own Wi-Fi again with the same password. To read it again, unplug the
machine, connect the module's USB-C to the PC and use the button above.

## Updates

New releases show up in the web UI's update settings and install on both boards over Wi-Fi. The phone app from the store
works for the basics but does not show the fork's additions.

To go back, see [Going back to Gaggiuino](going-back.md).

## More

[Documentation](https://github.com/pvyleta/gaggimate/tree/master/fork/docs) ·
[board details](https://github.com/pvyleta/gaggimate/blob/master/fork/docs/hardware/gaggiuino-v3-board.md) ·
[issues](https://github.com/pvyleta/gaggimate/issues) · GaggiMate by
[jniebuhr](https://github.com/jniebuhr/gaggimate) (CC BY-NC-SA 4.0) · Gaggiuino by the
[Gaggiuino project](https://github.com/Zer0-bit/gaggiuino); not affiliated with either.
