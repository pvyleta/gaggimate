---
title: Flash the BlackPill from the browser
---

# Flash the BlackPill from the browser

This page does what step 1's OpenOCD line in the [install guide](./) does, from Chrome or Edge: it erases the whole
STM32F411, writes the fork's bootloader at `0x08000000` and the controller (slot A) at `0x08004000`, reads every byte
back and compares it, and starts the new firmware.

It flashed the fork author's BlackPill on Windows on 2026-12-12. If it stops with an error, the
[OpenOCD line](./#step-1-flash-the-blackpill) is the fallback.

## Before you start

1. **Unplug the machine at the wall.** The ST-Link powers the BlackPill on its own.
2. Wire the ST-Link to the BlackPill's 4-pin SWD header as in the guide: **3V3 to 3.3V, DIO to SWDIO, CLK to SWCLK, GND
   to GND**, and plug the ST-Link into the PC. An ST-Link V2 (a clone is fine) or V2-1 works; an ST-Link V3 is not
   supported yet.
3. Set up [the USB driver](#the-usb-driver) once per PC, and close OpenOCD or STM32CubeProgrammer.

## The USB driver

Once per PC. A web page cannot install drivers, and the ST-Link does not bring one along.

- **Windows:** in [Zadig](https://zadig.akeo.ie/), *Options > List All Devices*, pick **STM32 STLink**, choose
  **WinUSB**, *Install Driver* (or *Replace Driver*). OpenOCD uses the same driver. Without it the ST-Link is missing
  from the browser's list, or the connection fails with "Access denied".
- **Linux:** install the `stlink-tools` or `openocd` package, which adds a udev rule, and replug the ST-Link. Or create
  `/etc/udev/rules.d/49-stlink.rules` with

  ```
  SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="3748", TAG+="uaccess"
  SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="374b", TAG+="uaccess"
  ```

  run `sudo udevadm control --reload-rules` and replug.
- **macOS, ChromeOS:** nothing to do.

The flasher refuses, before it erases anything, a chip that is not an STM32F411 with 512 KB, a read- or write-protected
chip, a supply below 2.7 V, and files that are not the fork's bootloader and slot A. Once the erase has started, the
BlackPill does not start until a flash completes; that is safe with the machine unplugged, and running the flasher (or
OpenOCD) again fixes it.

## Flash

<div id="stf" markdown="0">
  <p id="stf-unsupported" class="stf-fail" hidden>This browser cannot reach USB devices (WebUSB). Use Chrome or Edge on
    a PC, or the OpenOCD line in the guide.</p>
  <div id="stf-form">
    <fieldset>
      <legend>Firmware</legend>
      <label><input type="radio" name="stf-src" id="stf-src-site" checked>
        <span id="stf-src-site-label">Looking for the release files on this site...</span></label><br>
      <label><input type="radio" name="stf-src" id="stf-src-local"> Files from my PC, downloaded from the
        <a href="https://github.com/pvyleta/gaggimate/releases/latest">latest release</a>:</label>
      <div class="stf-files">
        <label>controller-stm32-blackpill-bootloader.bin <input type="file" id="stf-file-bootloader" accept=".bin"></label><br>
        <label>controller-stm32-blackpill-slot-a.bin <input type="file" id="stf-file-slot-a" accept=".bin"></label>
      </div>
    </fieldset>
    <p><label><input type="checkbox" id="stf-unplugged"> <strong>The machine is unplugged at the wall</strong>, and the
      ST-Link is wired to the BlackPill and plugged into this PC.</label></p>
    <p><button id="stf-start" disabled>Connect the ST-Link and flash</button></p>
    <ol id="stf-steps"></ol>
    <progress id="stf-bar" max="1" value="0"></progress>
    <div id="stf-result" hidden></div>
    <details>
      <summary>Log</summary>
      <pre id="stf-log"></pre>
    </details>
  </div>
</div>

<style>
  #stf fieldset { border: 1px solid var(--border); padding: 0.5em 1em; margin-bottom: 1em; }
  #stf .stf-files { margin: 0.3em 0 0 1.8em; font-size: 0.9em; }
  #stf button { font-size: 1.1em; padding: 0.4em 1.2em; }
  #stf progress { width: 100%; }
  #stf li.stf-done::after { content: " \2713"; color: var(--ok); }
  #stf li.stf-now { font-weight: bold; }
  #stf li.stf-failed { font-weight: bold; color: var(--fail); }
  #stf li.stf-failed::after { content: " \2717"; }
  #stf .stf-ok, #stf .stf-fail { padding: 0.6em 1em; margin: 1em 0; border-radius: 6px; }
  #stf .stf-ok { background: var(--ok-bg); border: 1px solid var(--ok); }
  #stf .stf-fail { background: var(--fail-bg); border: 1px solid var(--fail); }
  #stf pre { max-height: 20em; overflow: auto; }
</style>
<script type="module" src="stlink/flasher.js"></script>

## After the flash

Unplug the ST-Link from the PC, take its wires off the BlackPill, and go on with
[step 2 of the guide](./#step-2-flash-the-esp32-s3-module). Without the module the controller waits with
all its outputs off; that is expected.

## Credits

The ST-Link's USB protocol is from [webstlink](https://github.com/devanlai/webstlink) by Devan Lai, after
[pystlink](https://github.com/pavelrevak/pystlink) by Pavel Revak, both MIT-licensed; the copy and its licence are in
[`fork/site/stlink/webstlink/`](https://github.com/pvyleta/gaggimate/tree/master/fork/site/stlink/webstlink).
