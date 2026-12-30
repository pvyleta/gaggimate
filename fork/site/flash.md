---
title: MateUino Firmware Flasher
layout: flash
---

<div class="intro" markdown="0">
  <h1>MateUino Firmware Flasher</h1>
  <p>Flash GaggiMate for Gaggiuino hardware from Chrome or Edge on a PC.</p>
  <p class="fork"><span class="badge">Unofficial fork</span>
    <span>For a Gaggiuino PCB v3 only. Original GaggiMate boards:
      <a href="https://ota.gaggimate.eu/">ota.gaggimate.eu</a></span></p>
</div>

<section class="card" markdown="0">
  <div>
    <p class="step">Step 1</p>
    <h2>Choose a version</h2>
  </div>
  <div class="pickers">
    <fieldset>
      <legend>Channel</legend>
      <div class="tabs">
        <label><input type="radio" name="fw-channel" value="release" checked disabled><span>Releases</span></label>
        <label><input type="radio" name="fw-channel" value="test" disabled><span>Test builds</span></label>
      </div>
    </fieldset>
    <div class="version">
      <label for="fw-version">Version</label>
      <select id="fw-version" disabled></select>
    </div>
  </div>
  <p id="fw-about" class="meta" hidden><span id="fw-latest" class="badge">Latest</span>
    <span id="fw-published"></span>
    <span id="fw-test-note" hidden>A test build holds a change that is still being tried.</span></p>
  <p id="fw-none" class="alert fail" hidden>This site has no firmware right now. Download the files from the
    <a href="https://github.com/pvyleta/gaggimate/releases">releases</a>.</p>
</section>

<section class="install" markdown="0">
  <div>
    <p class="step">Step 2</p>
    <h2>Install on both boards</h2>
  </div>
  <label class="alert warn"><input type="checkbox" id="unplugged">
    <strong>The machine is unplugged at the wall.</strong></label>
  <div class="cards">
    <article class="card" id="blackpill">
      <h3>BlackPill</h3>
      <p class="about">Controller board inside the machine. Needs an ST-Link.</p>
      <p class="meta"><span id="stf-tag" class="badge tag" hidden></span></p>
      <p id="stf-unsupported" class="alert fail" hidden>This browser cannot reach USB devices. Use Chrome or Edge on a PC,
        or the <a href="./#openocd">OpenOCD line</a>.</p>
      <div id="stf-form">
        <button id="stf-start" class="primary" disabled>Install</button>
        <div id="stf-run" hidden>
          <ol id="stf-steps"></ol>
          <progress id="stf-bar" max="1" value="0"></progress>
          <div id="stf-result" role="status" hidden></div>
          <details>
            <summary>Log</summary>
            <pre id="stf-log"></pre>
          </details>
        </div>
        <details id="stf-local">
          <summary>Use files from my PC</summary>
          <label><input type="radio" name="stf-src" id="stf-src-site" checked>
            <span id="stf-src-site-label">Looking for the versions...</span></label>
          <label><input type="radio" name="stf-src" id="stf-src-local"> Files from my PC:</label>
          <label class="file">controller-stm32-blackpill-bootloader.bin
            <input type="file" id="stf-file-bootloader" accept=".bin"></label>
          <label class="file">controller-stm32-blackpill-slot-a.bin
            <input type="file" id="stf-file-slot-a" accept=".bin"></label>
        </details>
      </div>
    </article>
    <article class="card" id="module">
      <h3>Module</h3>
      <p class="about">ESP32-S3 headless module with the web interface.</p>
      <p class="meta"><span id="mod-tag" class="badge tag" hidden></span></p>
      <esp-web-install-button id="mod-install">
        <button slot="activate" id="mod-install-button" class="primary" disabled>Install</button>
        <span slot="unsupported" class="alert fail">This browser cannot flash over USB. Use Chrome or Edge on a PC.</span>
        <span slot="not-allowed" class="alert fail">Open this page over https to flash.</span>
      </esp-web-install-button>
      <p class="about">Resets the module's settings and Wi-Fi. Profiles and shots stay unless you erase.</p>
    </article>
  </div>
</section>

<section class="card" markdown="0">
  <h2>How to flash</h2>
  <div class="how">
    <div>
      <h3>BlackPill</h3>
      <ol class="numbers">
        <li><span>Wire the ST-Link to the 4-pin SWD header: <strong>3V3 to 3.3V, DIO to SWDIO, CLK to SWCLK, GND to
          GND</strong>. Plug it into the PC.</span></li>
        <li><span>First time on this PC: set up <a href="#the-usb-driver">the USB driver</a>.</span></li>
        <li><span>Click <strong>Install</strong> and select the ST-Link.</span></li>
      </ol>
    </div>
    <div>
      <h3>Module</h3>
      <ol class="numbers">
        <li><span>Connect its USB-C to the PC. With two ports, use the one marked <strong>COM</strong> or
          <strong>UART</strong>.</span></li>
        <li><span>Click <strong>Install</strong> and select the serial port. For a first install, allow the
          erase.</span></li>
        <li><span>Go on with <a href="./#step-3-first-start">the first start</a>.</span></li>
      </ol>
    </div>
  </div>
</section>

<section class="card" id="wi-fi" markdown="0">
  <h2>Module Wi-Fi</h2>
  <div class="how">
    <div id="wi-fi-password">
      <p class="about">Name and password of the module's own Wi-Fi.</p>
      <button id="wfp-start">Show Wi-Fi password</button>
      <div id="wfp-found" hidden>
        <p>Wi-Fi <code id="wfp-ssid"></code></p>
        <p>Password <code id="wfp-password"></code> <button id="wfp-copy">Copy</button></p>
        <div id="wfp-qr" role="img" aria-label="QR code that joins this Wi-Fi"></div>
      </div>
      <p id="wfp-status" role="status"></p>
      <p id="wfp-unsupported" class="alert fail" hidden>This browser cannot read the USB port. Use Chrome or Edge on a
        PC.</p>
    </div>
    <div id="change-wi-fi">
      <p class="about">Home Wi-Fi it joins. Only for versions after v1.10.0-mateuino2.</p>
      <improv-wifi-serial-launch-button>
        <button slot="activate">Change Wi-Fi</button>
        <span slot="unsupported" class="alert fail">This browser cannot use the USB port. Use Chrome or Edge on a
          PC.</span>
        <span slot="not-allowed" class="alert fail">Open this page over https to change the Wi-Fi.</span>
      </improv-wifi-serial-launch-button>
    </div>
  </div>
</section>

<section class="card" markdown="0">
  <h2>Help</h2>
  <details>
    <summary>The ST-Link's USB driver</summary>
    <ul id="the-usb-driver">
      <li><strong>Windows:</strong> in <a href="https://zadig.akeo.ie/">Zadig</a>, <em>Options &gt; List All Devices</em>,
        pick <strong>STM32 STLink</strong>, choose <strong>WinUSB</strong>, <em>Install Driver</em> (or <em>Replace
        Driver</em>).</li>
      <li><strong>Linux:</strong> install the <code>stlink-tools</code> or <code>openocd</code> package and replug the
        ST-Link. Or create <code>/etc/udev/rules.d/49-stlink.rules</code> with
<pre>SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="3748", TAG+="uaccess"
SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="374b", TAG+="uaccess"</pre>
        run <code>sudo udevadm control --reload-rules</code> and replug.</li>
      <li><strong>macOS, ChromeOS:</strong> nothing to do.</li>
    </ul>
  </details>
  <details>
    <summary>The BlackPill does not flash</summary>
    <ul>
      <li>Close OpenOCD and STM32CubeProgrammer.</li>
      <li>An ST-Link V2 (a clone is fine) or V2-1 works. An ST-Link V3 is not supported.</li>
      <li>The flasher refuses a chip that is not an STM32F411 with 512 KB or is write-protected, and files that are not
        the fork's.</li>
      <li>If it stops after the erase, run it again or use the <a href="./#openocd">OpenOCD line</a>.</li>
    </ul>
  </details>
  <details>
    <summary>The module does not connect</summary>
    <ul>
      <li>Hold <strong>BOOT</strong>, tap <strong>RST</strong>, release BOOT and try again.</li>
      <li>Without the browser: <code>esptool --chip esp32s3 erase_flash</code>, then <code>esptool --chip esp32s3
        write_flash 0x0 display-headless-n16r8-factory.bin</code> (from the
        <a href="https://github.com/pvyleta/gaggimate/releases">releases</a>).</li>
    </ul>
  </details>
</section>

<script>
  // ESP Web Tools and the Improv button each bring the same Material elements (md-ripple and others), and a second
  // define() of a name throws: the dialog opened second would stay empty. The first definition serves both.
  const define = customElements.define.bind(customElements);
  customElements.define = (name, ...rest) => customElements.get(name) || define(name, ...rest);
</script>
<script type="module" src="https://unpkg.com/esp-web-tools@10.5.2/dist/web/install-button.js?module"></script>
<script type="module" src="https://unpkg.com/@improv-wifi/serial-sdk@3.1.1/dist/web/serial-launch-button.js?module"></script>
<script type="module" src="flash/picker.js"></script>
<script type="module" src="stlink/flasher.js"></script>
<script type="module" src="module/wifi-password.js"></script>
