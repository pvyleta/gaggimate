---
title: Flash MateUino
---

# Flash MateUino

For the first install, or when an update over Wi-Fi is not possible. The [install guide](./) has the hardware, the wiring
and the first start.

**Unplug the machine at the wall.** Use Chrome or Edge on a PC.

## Version

<div id="fw" class="flash-card" markdown="0">
  <label>Channel
    <select id="fw-channel" disabled>
      <option value="release">Releases</option>
      <option value="test">Test builds</option>
    </select></label>
  <label>Version <select id="fw-version" disabled></select></label>
  <p id="fw-test-note" hidden>A test build holds a change that is still being tried.</p>
  <p id="fw-none" class="flash-fail" hidden>This site has no firmware right now. Download the files from the
    <a href="https://github.com/pvyleta/gaggimate/releases">releases</a>.</p>
</div>

Flash both boards with the same version.

## BlackPill

Wire the ST-Link to the BlackPill's 4-pin SWD header: **3V3 to 3.3V, DIO to SWDIO, CLK to SWCLK, GND to GND**. Plug it
into the PC and set up [the USB driver](#the-usb-driver), once per PC. Close OpenOCD and STM32CubeProgrammer.

<div id="stf" class="flash-card" markdown="0">
  <p id="stf-unsupported" class="flash-fail" hidden>This browser cannot reach USB devices. Use Chrome or Edge on a PC, or
    the <a href="./#openocd">OpenOCD line</a>.</p>
  <div id="stf-form">
    <label><input type="radio" name="stf-src" id="stf-src-site" checked>
      <span id="stf-src-site-label">Looking for the versions...</span></label><br>
    <label><input type="radio" name="stf-src" id="stf-src-local"> Files from my PC:</label>
    <div class="stf-files">
      <label>controller-stm32-blackpill-bootloader.bin <input type="file" id="stf-file-bootloader" accept=".bin"></label><br>
      <label>controller-stm32-blackpill-slot-a.bin <input type="file" id="stf-file-slot-a" accept=".bin"></label>
    </div>
    <p><label><input type="checkbox" id="stf-unplugged"> <strong>The machine is unplugged at the wall.</strong></label></p>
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

An ST-Link V2 (a clone is fine) or V2-1 works; an ST-Link V3 is not supported. The flasher refuses a chip that is not an
STM32F411 with 512 KB or is write-protected, and files that are not the fork's. If it stops after the erase, run it again
or use the [OpenOCD line](./#openocd).

### The USB driver

- **Windows:** in [Zadig](https://zadig.akeo.ie/), *Options > List All Devices*, pick **STM32 STLink**, choose
  **WinUSB**, *Install Driver* (or *Replace Driver*).
- **Linux:** install the `stlink-tools` or `openocd` package and replug the ST-Link. Or create
  `/etc/udev/rules.d/49-stlink.rules` with

  ```
  SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="3748", TAG+="uaccess"
  SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="374b", TAG+="uaccess"
  ```

  run `sudo udevadm control --reload-rules` and replug.
- **macOS, ChromeOS:** nothing to do.

## Module

Connect the ESP32-S3 module's USB-C to the PC (on a two-port board, the one marked **COM** or **UART**).

<div id="mod" class="flash-card" markdown="0">
  <h3>Install</h3>
  <p>Pick the port, choose <strong>Install</strong> and, for a first install, allow the erase. Every install
    resets the module's settings and its Wi-Fi; profiles and shots stay unless you erase.</p>
  <esp-web-install-button id="mod-install">
    <button slot="activate" id="mod-install-button" disabled>Install GaggiMate on the module</button>
    <span slot="unsupported">This browser cannot flash over USB. Use Chrome or Edge on a PC.</span>
    <span slot="not-allowed">Open this page over https to flash.</span>
  </esp-web-install-button>

  <h3 id="wi-fi-password">Show the Wi-Fi password</h3>
  <p>The name and password of the module's own Wi-Fi.</p>
  <div id="wfp">
    <p><button id="wfp-start">Show the Wi-Fi password</button></p>
    <div id="wfp-found" hidden>
      <p>Wi-Fi <code id="wfp-ssid"></code>, password <code id="wfp-password"></code>
        <button id="wfp-copy">Copy</button></p>
      <div id="wfp-qr" role="img" aria-label="QR code that joins this Wi-Fi"></div>
    </div>
    <p id="wfp-status" role="status"></p>
    <p id="wfp-unsupported" hidden>This browser cannot read the USB port. Use Chrome or Edge on a PC.</p>
  </div>

  <h3 id="change-wi-fi">Change Wi-Fi</h3>
  <p>Sets the home Wi-Fi the module joins. Needs a release newer than v1.10.0-mateuino2 on the module.</p>
  <improv-wifi-serial-launch-button>
    <button slot="activate">Change Wi-Fi</button>
    <span slot="unsupported">This browser cannot use the USB port. Use Chrome or Edge on a PC.</span>
    <span slot="not-allowed">Open this page over https to change the Wi-Fi.</span>
  </improv-wifi-serial-launch-button>
</div>

If the install cannot connect, hold **BOOT**, tap **RST**, release BOOT and try again. Without the browser:
`esptool --chip esp32s3 erase_flash`, then `esptool --chip esp32s3 write_flash 0x0 display-headless-n16r8-factory.bin`
(from the [releases](https://github.com/pvyleta/gaggimate/releases)).

Then go on with [the first start](./#step-3-first-start).

<style>
  .flash-card { border: 1px solid var(--border); border-radius: 6px; padding: 1em; margin: 1em 0; }
  .flash-card h3:first-child { margin-top: 0; }
  .flash-card button { padding: 0.4em 1.2em; }
  .flash-card select { font: inherit; max-width: 100%; }
  #fw label { display: inline-block; margin-right: 1.5em; }
  .flash-ok, .flash-fail { padding: 0.6em 1em; margin: 1em 0; border-radius: 6px; }
  .flash-ok { background: var(--ok-bg); border: 1px solid var(--ok); }
  .flash-fail { background: var(--fail-bg); border: 1px solid var(--fail); }
  #stf .stf-files { margin: 0.3em 0 0 1.8em; font-size: 0.9em; overflow-wrap: anywhere; }
  #stf progress { width: 100%; }
  #stf li.stf-done::after { content: " \2713"; color: var(--ok); }
  #stf li.stf-now { font-weight: bold; }
  #stf li.stf-failed { font-weight: bold; color: var(--fail); }
  #stf li.stf-failed::after { content: " \2717"; }
  #stf pre { max-height: 20em; overflow: auto; }
  #wfp-password { font-size: 1.2em; white-space: pre-wrap; user-select: all; }
  #wfp-qr { width: 200px; }
  #wfp-qr svg { display: block; width: 100%; height: auto; }
  #wfp-status:empty { display: none; }
</style>
<script type="module" src="https://unpkg.com/esp-web-tools@10.5.2/dist/web/install-button.js?module"></script>
<script type="module" src="https://unpkg.com/@improv-wifi/serial-sdk@3.1.1/dist/web/serial-launch-button.js?module"></script>
<script type="module" src="flash/picker.js"></script>
<script type="module" src="stlink/flasher.js"></script>
<script type="module" src="module/wifi-password.js"></script>

## Credits

The ST-Link's USB protocol is from [webstlink](https://github.com/devanlai/webstlink) by Devan Lai, after
[pystlink](https://github.com/pavelrevak/pystlink) by Pavel Revak (both MIT;
[copy and licence](https://github.com/pvyleta/gaggimate/tree/master/fork/site/stlink/webstlink)). The QR code is drawn by
[qrcode-generator](https://github.com/kazuhikoarase/qrcode-generator) by Kazuhiko Arase (MIT;
[copy and licence](https://github.com/pvyleta/gaggimate/tree/master/fork/site/module/qrcode)).
