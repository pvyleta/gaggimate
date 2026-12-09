# SHELVED: ideas set aside

These were part of earlier sessions and do not serve the current goal: a drop-in software
swap on the owner's unchanged Gaggiuino hardware (see [HANDOVER.md](HANDOVER.md)). Each one
is preserved on a local branch with its docs and code as they last stood. Nothing on these
branches has run on hardware.

Shelved on 2026-12-06 by the owner.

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

## 4. Whole-machine simulation (SQ-07 stage 5)

Shelved on 2026-12-09 by the owner, once SQ-07 stage 4 had the BlackPill running in Renode
on the PC. There is no branch: nothing of it has started. The plan is stage 5 of
[docs/fork/side-quests/SQ-07-simulate-the-machine.md](side-quests/SQ-07-simulate-the-machine.md), and
card [T-75](tasks/T-75.md) holds it.

**Idea.** Run the module's real firmware (`display-sim`) and the BlackPill sim together,
talking over a simulated J1, so that a controller update through the module, an update cut
off part way and the revert to the old slot can be checked on the PC before the machine.

**To revive.** Follow T-75: set it to `proposed`, answer SQ-07's Q3, and split it into one
card per session (5a to 5d).

## 5. The heater-rise check (T-77, T-93)

Shelved on 2026-12-09 by the owner (D-T95-1), after the first bench attempts. The code stays on `master`, behind a flag.

**Idea.** Stop a boiler heater that runs at 90 % or more while the boiler's reading does not rise 3 C in 30 s. A thermocouple
that comes off the boiler reads room temperature, so the PID holds 100 % and nothing else stops it before the thermal fuse.
See [T-77](tasks/T-77.md) and STM32-PORT.md section 15.

**Why shelved.** The owner's call, for now. Its limits were never tuned on the machine (T-93), and it has not seen a cold
heat-up (L-T94-1). R-T95-1 says what the machine does without it.

**Where.** `lib/GaggiMateController/src/peripherals/HeaterRiseGuard.h`, `GaggiMateController::checkHeaterRise()`, the host test
`test/test_heater_rise_guard` and `sim-stm32/tests/heater_rise.robot` (its trip test skipped). `GM_HEATER_RISE_TRIP`, which no
env sets, turns the check on.

**To revive.** Add `-DGM_HEATER_RISE_TRIP` to `controller-stm32-blackpill`, take the `Skip` out of `heater_rise.robot` and delete its first test (it asserts the off state), do
[T-93](tasks/T-93.md) (tune the limits on a cold boiler, per machine) and T-77's bench, and set both cards back to `open`.
