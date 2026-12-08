# SHELVED: ideas set aside

These were part of earlier sessions and do not serve the current goal: a drop-in software
swap on the owner's unchanged Gaggiuino hardware (see [HANDOVER.md](HANDOVER.md)). Each one
is preserved on a local branch with its docs and code as they last stood. Nothing on these
branches has run on hardware.

Sections 1 to 3 were shelved on 2026-12-06 by the owner, section 4 on 2026-12-08.

## 1. ESP32-S3 controller in the BlackPill socket (RedPill or custom adapter)

**Idea.** Pull the BlackPill and plug in an ESP32-S3 board that reproduces GaggiMate Pro
Rev 1.1's GPIOs, then run the stock ESP32 controller firmware with an extra board config.
The candidate board was the **RedPill for GaggiaBoard V2/V3** (PCBWay shared project,
ESP32-S3-MINI-1-N8, CC BY-SA 3.0). It was never ordered.

**Why shelved.** It is a hardware swap, not a software swap. It also needed board work the
original setup does not: a pull-down on the pump drive pin, protection for the 5 V HX711 data
lines, a check of the RedPill's solder jumper defaults, and a module without PSRAM against a
board definition that assumes it.

**Where.** Branch `shelved/redpill-adapter` (commit `d3f1058`; `origin/gaggiuino-v3-port`
points at the same commit). On that branch: `ADAPTER.md` (RedPill schematic read-out, pin
table, open items), LEDGER entries L-130, L-131, R-01, R-06, R-11 to R-14, D-03, D-09, Q-04,
Q-08, the `GAGGIUINO_V3_ESP` config and the envs `controller-gaggiuino-v3` and
`controller-gaggiuino-v3-ads1115`.

**What the current work kept from it.** The ADS1015 patch (`GM_ADC_ADS1015`, D-07), the
fixed board selection (D-08) and the boot-time hardware check (L-129) are shared with the
STM32 build and stay on the main branch.

## 2. Touch display (square 480x480 panel)

**Idea.** Replace the screenless setup with a square 480x480 touch panel so GaggiMate's
480x480 UI fits unchanged. A driver for the **Waveshare ESP32-S3-Touch-LCD-4, hardware
V4.0** was written (`Waveshare4Driver`, `Waveshare4Panel`, detection by an I2C probe of its
helper chip) and builds in `env:display`. The panel was never ordered.

**Why shelved.** A separate effort. The drop-in goal keeps the existing headless ESP32-S3
module on J1. Note for a revival: that Waveshare board has no TTL UART (its GPIO43/44 feed an
RS485 transceiver), so it was planned to link over BLE, and the STM32 controller has no BLE.
Pairing a touch panel with the BlackPill needs a wired UART on the panel side.

**Where.** Branch `shelved/square-display` (commit `3366b74`; the older branch name
`gaggiuino-v3-port` points at the same commit and is checked out in `.worktrees/display`). It
builds on the RedPill state above. On that branch: the driver under
`src/display/drivers/Waveshare4*`, its unit tests in `test/test_waveshare4_math/`, and LEDGER
section 5 (L-200 to L-210), R-15, D-02, D-05, D-10 (panel choice), Q-03.

## 3. Upstreaming

Contributing the port to `jniebuhr/gaggimate` needs a signed CLA (`CONTRIBUTING.md`). Not
planned. Do not push to `upstream`.

## 4. Updating the module over Wi-Fi (SQ-05)

**Idea.** Send new module firmware from the PC over Wi-Fi, so that no USB cable is needed. The
design recommends ArduinoOTA on the module and `espota` on the PC behind a new flag,
`-DGM_OTA_PUSH`, with a password kept out of git.

**Why shelved.** The owner set it aside for now (2026-12-08). The module is flashed over USB.
SQ-02, which updates the BlackPill from the module, does not depend on it.

**Where.** Branch `shelved/module-wifi-update` (commit `852ebe5`): the design only, in
`side-quests/SQ-05-module-update-over-wifi.md` with its index row. Nothing was built or run. The
number SQ-05 is taken. Its open questions Q1 to Q8 are unanswered.

**Check before a revival** (read from the code by that design, not tested): Arduino's start-up
accepts any new image at once, so the module has no effective rollback today; and upstream's
web UI update does not check that the machine is idle.
