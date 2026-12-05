# PLAN: GaggiMate on the Gaggiuino PCB v3

How to get from "research done" to "espresso machine running GaggiMate on the
Gaggiuino v3 board with a square touch display". Evidence lives in
[LEDGER.md](LEDGER.md) (IDs like L-120, R-02 refer to it). Current state and
next actions are in [HANDOVER.md](HANDOVER.md).

As of 2026-12-05. Nothing below has been built, compiled or tested. Every code
block is a **draft**.

## 1. Goal and non-goals

**Goal.** Run the GaggiMate firmware on the owner's socketed-BlackPill Gaggiuino
PCB v3 (D-01), driven by a simple (not round) touch display (D-02), keeping the
board's mains-side hardware unchanged.

**Non-goals.**
- Porting the controller firmware to STM32 (D-04).
- Changing the mains-side circuits of the v3 board.
- Keeping Gaggiuino firmware running at the same time. The swap is reversible
  (BlackPill goes back in the socket) but the two firmwares do not coexist.
- Upstreaming, unless the owner decides to (Q-07).

## 2. Target architecture

```
                     mains side (unchanged)
  +--------------------------------------------------------------+
  | Gaggiuino PCB v3: triac pump, valve SSR, SSR outputs,        |
  | zero-cross optocoupler, MAX31855, ADC, 5 V PSU               |
  |                                                              |
  |   BlackPill sockets (2 x 1x20)                               |
  |        |                                                     |
  |   [ ADAPTER ]  ESP32-S3 N8R8  -- GaggiMate CONTROLLER fw     |
  +--------|--------------------------------------+--------------+
           |  J1 (5 V, TX, RX, GND)               |
           |  UART, COBS + CRC16                  | J9 / J12 / J13 / J4 / J6 / J7 / J8
           v                                      v  (existing machine wiring)
  [ ESP32-S3 + square 480x480 touch panel ]
        GaggiMate DISPLAY fw (UI, Wi-Fi, web UI, profiles)
```

Evidence: L-100 to L-106 (two firmwares, UART link on J1), L-103
(`enableUart(ext4, ext5)`), L-200 to L-206 (displays).

## 3. Rules that apply to every phase

1. **Mains is lethal.** Any step marked MAINS needs an isolation transformer,
   an RCD, an insulated work area and a second person aware. Do the
   low-voltage steps first. Never touch the board while it is powered from
   mains.
2. **Loads off until proven.** Until Phase 7, the heater, pump and valve are
   disconnected. Check outputs with LEDs or a meter.
3. **Do not weaken safety code.** Leave GaggiMate's thermal-runaway shutoff and
   link-loss watchdog (the controller's ping watchdog, see the UART README)
   untouched. R-08.
4. **Verify the schematic against the real board** before building hardware
   from it (R-10).
5. **Keep the firmware diff small and isolated** (new config, new env, one
   registration call, new driver). It keeps rebasing on `upstream/master`
   cheap.
6. **One thing at a time.** Each phase has a gate. Do not start the next phase
   until the gate passes.

## 4. Phases

Legend: `[ ]` open, `[x]` done. Owner: **O** = owner (needs the physical
board or a purchase), **A** = an agent can do it from the repo.

### Phase 0: Repo and tooling

- [x] A: Fork `jniebuhr/gaggimate` to the owner's account, shallow clone, branch
  `gaggiuino-v3-port`, `upstream` remote. (D-06)
- [x] A: Add LEDGER.md, PLAN.md, HANDOVER.md at the repo root.
- [x] O: Move the working copy out of the OneDrive-synced Documents folder (it
  would have synced `.pio/` build output and `node_modules/`). Done 2026-12-05:
  it now lives in `%USERPROFILE%\pvyleta\gaggimate`.
- [x] A: Install PlatformIO Core (`python -m pip install --user platformio`;
  invoke it as `python -m platformio`, it is not on PATH).
- [x] A: Build the stock `controller` env as a baseline
  (`python -m platformio run -e controller`). SUCCESS on 2026-12-05 at `459b16f`:
  flash 735,153 B (22.0% of the 3,342,336 B app partition), RAM 61,812 B (18.9%).
  The first run took about 31 minutes, almost all package downloads; it also
  pip-installed `grpcio` and `grpcio-tools` into the user's Python for nanopb.
- [x] A: Build the stock `display-headless-8m` env as a baseline. SUCCESS on
  2026-12-05: flash 2,283,173 B (68.3% of the same app partition), RAM 82,652 B
  (25.2%), 3 min 49 s with the toolchains already cached. The display envs run
  `scripts/embed_webui_pre.py`, which stubs an empty web bundle if
  `scripts/build_webui.sh` has not been run (see the comment in `platformio.ini`),
  so this flash figure is **without the real web UI**. Re-measure after
  `scripts/build_webui.sh` before trusting the headroom.
- [ ] A: `git fetch --unshallow` if history is needed (large: roughly 955 MB).

Gate: both stock envs build on this machine. **Passed 2026-12-05.** (`git fetch
--unshallow` is still open and optional.)

### Phase 1: Verify the hardware on the real board (no firmware)

Everything in LEDGER section 2 came from the Eagle file, not from the board.

- [ ] O: Photograph the board. Confirm it is the socketed v3 (BlackPill in two
  female headers) and note any silkscreen revision.
- [ ] O: With the BlackPill removed and the board unpowered, do continuity checks from each
  BlackPill socket pin in LEDGER 7 to its connector pad (J1, J4 to J9, J27).
  Record mismatches in the ledger.
- [ ] O: Read the marking on the ADC (U4). ADS1015 or ADS1115? (Q-01, R-02.)
- [ ] O: Measure the socket geometry (pin pitch and row spacing) for the adapter.
- [ ] O: With the board powered **from the 5 V rail only** (bench supply into the
  5 V pin, mains disconnected), confirm the 3.3 V rail, and see what the stock
  BlackPill does to it (L-030).
- [ ] O: Check whether the HX711 module is on 5 V and whether a scale is used
  at all (Q-02, R-01).
- [ ] O: Check the IRM-10-5 datasheet for isolation (Q-06).
- [ ] O: Keep the existing BlackPill and a copy of its firmware release so the
  swap can be undone.

Gate: the pin map in LEDGER 7 is confirmed or corrected, and U4 is identified.

### Phase 2: Adapter hardware

Purpose: carry an ESP32-S3 N8R8 module in the BlackPill footprint and route its
GPIOs per LEDGER 7.

- [ ] A/O: Search for an existing ESP32-S3 board in the BlackPill footprint
  (Q-04). If none, design a small carrier PCB or build on perfboard.
- [ ] A: Produce the adapter schematic and netlist from LEDGER 7. Must include:
  - two 1x20 male headers matching the socket (Phase 1 geometry);
  - ESP32-S3 module with its own strapping, EN/BOOT access and native USB (GPIO19/20)
    reachable from outside the enclosure;
  - one 3.3 V source only (R-06): either power the module from the board's 3.3 V
    rail (check IC1 headroom) or fit an LDO and leave the rail unfed. Decide and
    document;
  - a Schottky diode (or equivalent) so USB 5 V cannot back-feed the PSU rail (R-06);
  - a 10 k pull-down on GPIO9 (pump drive) so the optotriac stays off during
    reset (R-07);
  - HX711 D1 and D2 (GPIO18, GPIO39) protected from 5 V: a resistor divider or
    a level shifter, or a note that the HX711 runs at 3.3 V (R-01);
  - the board-detect divider on GPIO11 fed from GPIO40 (R-05) if the unpatched
    detection route is chosen;
  - no routing on GPIO 33 to 37 (octal PSRAM).
- [ ] O: Order or build the adapter and an ADS1115 if needed (R-02).
- [ ] O: If the ADC is an ADS1015 and the chip route is chosen, replace U4 with
  an ADS1115 (check the footprint is the same package first).

Gate: on the bench with no mains, the adapter in the socket shows the right
voltages on 3.3 V, 5 V and the signal pins, and USB does not back-feed.

### Phase 3: Controller firmware

All changes are DRAFTS. Keep them in new code paths so nothing changes for stock
boards.

1. **Board config.** Add to `lib/GaggiMateController/src/ControllerConfig.h`:

   ```cpp
   // DRAFT, not compiled. Same GPIOs as GM_PRO_REV_11 on purpose (LEDGER 4.3, 7).
   const ControllerConfig GAGGIUINO_V3_ESP = {.name = "Gaggiuino PCB v3 (ESP32-S3 adapter)",
                                              .autodetectValue = 7, // free ID (L-111)
                                              .heaterPin = 14,      // PA15, J9 SSR1
                                              .altPin = 47,         // PA8, J9 SSR2 (role: Q-05)
                                              .altOn = 1,
                                              .pumpPin = 9,         // PA1, optotriac + triac
                                              .pumpSensePin = 21,   // PA0, zero-cross
                                              .pumpOn = 1,
                                              .valvePin = 10,       // PC13, valve SSR
                                              .valveOn = 1,
                                              .pressureScl = 41,    // PB6
                                              .pressureSda = 42,    // PB7
                                              .maxSckPin = 6,       // PA5
                                              .maxCsPin = 7,        // PA6
                                              .maxMisoPin = 4,      // PB4
                                              .brewButtonPin = 38,  // PC14
                                              .steamButtonPin = 48, // PC15
                                              .scaleClkPin = 17,    // PB0
                                              .scaleDat0Pin = 18,   // PB8
                                              .scaleDat1Pin = 39,   // PB9
                                              .sunriseSclPin = 44,  // not wired on V3
                                              .sunriseSdaPin = 43,  // not wired on V3
                                              .ext1Pin = 1,
                                              .ext2Pin = 2,
                                              .ext3Pin = 8,
                                              .ext4Pin = 12,        // PA3, UART RX from display
                                              .ext5Pin = 13,        // PA2, UART TX to display
                                              .capabilites =
                                                  {
                                                      .dimming = true,
                                                      .pressure = true,
                                                  },
                                              .adcRates = {500, 0, 0, 0}, // lower if I2C is marginal (R-03)
                                              .pressureControlRate = PressureControlRate::Hz60};
   ```

   Check that `ext1` to `ext3` (GPIO 1, 2, 8) are left unconnected on the adapter,
   or that nothing in the controller drives them (the addon detection in
   `GaggiMateController.cpp` around `detectAddon()` uses `ext2Pin` and `ext3Pin`
   as an I2C bus; confirm it does nothing harmful when nothing is attached).

2. **Registration.** The constructor fills the list (`GaggiMateController.cpp:18-24`),
   and `setup()` calls `detectBoard()` (line 42). So register before `setup()` in
   `src/controller/main.cpp`:

   ```cpp
   // DRAFT
   void setup() {
       Serial.begin(115200);
   #ifdef GAGGIUINO_V3
       controller.registerBoardConfig(GAGGIUINO_V3_ESP);
   #endif
       controller.setup();
   }
   ```

3. **Build env.** In `platformio.ini`:

   ```ini
   ; DRAFT
   [env:controller-gaggiuino-v3]
   extends = env:controller
   build_flags =
       ${env:controller.build_flags}
       -DGAGGIUINO_V3
   ```

4. **Board detection.** Pick one:
   - (a) Divider reading about 750 mV on GPIO11 when GPIO40 is high (ID 7 covers
     700 to 799 mV). Example: 22 k + 12 k from GPIO40 to GPIO11, 10 k from GPIO11
     to GND gives 750 mV. (L-112)
   - (b) Patch `detectBoard()` to skip detection when `GAGGIUINO_V3` is defined.
     More invasive, no hardware.
   - (c) For first bring-up only: a divider for ID 4 (400 to 499 mV, for example
     47 k over 7.5 k gives about 454 mV) and run the unmodified `controller` env.
     It will report itself as "GaggiMate Pro Rev 1.1".
5. **ADC.** Pick one (R-02):
   - (a) Fit an ADS1115. No firmware change.
   - (b) Patch `ADSAdc.cpp/.h` for the ADS1015: the `ADS1015` class, its data-rate
     code (the ADS1015 has different SPS settings, up to 3300), the 12-bit result
     range (`ADC_STEP`, `_adc_floor` and range in `PressureSensor`), and the
     conversion wait (`ADC_CONVERSION_WAIT_US` is sized for 860 SPS). Keep it
     behind a build flag so the ADS1115 path is untouched.
6. **Unit tests.** Add or extend nothing in `test/` unless the patch touches
   logic covered there. Run `pio test -e native` to make sure nothing regresses.

Gate: `pio run -e controller-gaggiuino-v3` builds, and `pio test -e native` passes.

### Phase 4: Low-voltage bring-up (no mains, loads off)

Powered from a bench 5 V supply or USB only, with the adapter in the board.

- [ ] O: Flash the controller over USB (hold BOOT while plugging in; the web
  flasher does not apply to custom builds, L-106).
- [ ] A/O: Serial log shows `Using Board: Gaggiuino PCB v3...` and no reboot loop.
- [ ] O: Thermocouple: reading plausible at room temperature. Unplug it and
  confirm the controller reports a sensor fault.
- [ ] O: Pressure: reads about 0 bar open to air (0.5 V from the transducer); pressing
  or blowing gives a sensible change.
- [ ] O: Brew and steam switches register on the right inputs.
- [ ] O: Scale reads and tares (only after R-01 is resolved).
- [ ] O: Outputs: with loads off, toggling heater and SSR2 shows 5 V on J9; the valve
  SSR input LED and the pump optotriac LED light as commanded.
- [ ] O: Pump zero-cross on a logic analyser. This needs the mains side live, so
  it belongs in Phase 7. Skip here.

Gate: every input and output behaves correctly with loads disconnected.

### Phase 5: Display link with a headless display

De-risks the link before any driver work.

- [ ] A: Build `display-headless-8m` (XIAO ESP32-S3 target) and flash it.
- [ ] O: Wire its UART to J1 (5 V, TX, RX, GND). Pins come from `HeadlessDriver.h`
  (`UART_TX_PIN`, and its RX counterpart); check them when wiring.
- [ ] O: Confirm the link comes up on UART (not BLE) and the web UI shows live
  temperature and pressure.
- [ ] A/O: Test OTA of the controller over UART from the display.
- [ ] O: Pull J1 while running and confirm the controller's link-loss behaviour
  (heater, pump and valve off). Still with loads disconnected.

Gate: web UI shows live data over the wired link, and link loss is safe.

### Phase 6: Square touch display

The UI is hardcoded at 480x480 (L-201). A square 480x480 panel needs only a new
driver (L-206). Candidates: Waveshare ESP32-S3-Touch-LCD-4 or Guition
ESP32-S3-4848S040 (L-205, UNVERIFIED).

- [ ] O: Choose the panel (Q-03) and obtain the vendor schematic and pin table.
  Do not trust the snippets in the ledger for pin numbers.
- [ ] A: Add `src/display/drivers/<Panel>Driver.{h,cpp}` modelled on
  `WaveshareDriver` (RGB panel, expander if any) and `LilyGoDriver`. Touch through
  SensorLib (GT911 is supported by that library family; confirm the version in
  `platformio.ini`, 0.2.3).
- [ ] A: Report the UART pins via `supportsUART()` and `getUARTConf()` (`Driver.h`) so
  the display uses the wired link to J1.
- [ ] A: Hook into `Controller::setupPanel()` (`src/display/core/Controller.cpp:197-250`):
  new `PANEL_*` value, cache and detection branch (an I2C probe of the touch chip
  works if it does not collide with the AMOLED probe), and the `gaugeSetpointsInside`
  choice.
- [ ] A: New board JSON under `boards/` if the module differs (the LilyGo one is 16 MB,
  `default_16MB.csv`, `qio_opi`).
- [ ] A: New PlatformIO env, for example `[env:display-square480]`, extending `env:display`.
- [ ] O: Check the round-UI layout on a square panel (arcs, corner clipping, the
  position of indicators) and decide whether any cosmetic EEZ changes are wanted.
- [ ] O: Power the display from J1's 5 V (check current draw against the PSU
  headroom: IRM-10-5 is a 10 W module) or from its own supply.

Gate: UI renders, touch works, and the display drives the controller over J1.

### Phase 7: Mains tests (staged)

MAINS steps: isolation transformer, RCD, insulated area. Machine in a safe
state, no one near the group head.

1. [ ] O: Zero-cross: with mains applied and the pump and heater loads off, capture
   PA0 on a logic analyser. Confirm the polarity and pulse width, and the
   `FALLING` edge assumption (R-04).
2. [ ] O: Valve alone. Does the 3-way valve click on command.
3. [ ] O: Pump alone, into water, short runs. Check the dimming: pressure follows
   the profile, no audible chopping beyond what Gaggiuino did. Tune the last PSM
   argument (L-122).
4. [ ] O: Heater alone, with water in the boiler and the thermocouple in place.
   Watch the temperature rise and the PID behave.
5. [ ] O: Fault injection, one at a time: unplug the thermocouple (heater must
   cut), unplug J1 (everything must go off), remove the pressure sensor.
6. [ ] O: Confirm an independent thermal cutout in the machine still protects the
   boiler regardless of firmware.
7. [ ] O: A full shot with a profile, then a steam cycle.

Gate: all fault injections end in a safe state.

### Phase 8: Documentation and optional upstreaming

- [ ] A: Move findings into proper docs (a wiring page for the adapter, a pin map
  table) and keep LEDGER/PLAN/HANDOVER current.
- [ ] A: Publish adapter design files under a licence compatible with
  CC BY-NC-SA 4.0 (R-09).
- [ ] O: Decide whether to upstream (Q-07). That requires the CLA
  (`CONTRIBUTING.md`, `.clabot`) and a PR from the fork. Do not push to
  `upstream`.

## 5. Dependencies and shopping list (proposed)

- ESP32-S3 module or dev board with N8R8 (octal PSRAM, 8 MB flash). L-105.
- Two 1x20 male 2.54 mm headers (geometry from Phase 1), or a custom carrier PCB.
- ADS1115 in the same package as U4 (if the chip route is taken).
- Resistors for the detection divider and the pump-pin pull-down; a Schottky
  diode; protection for the HX711 data lines.
- A square 480x480 capacitive touch ESP32-S3 board (Q-03).
- A XIAO ESP32-S3 (for Phase 5), or any board the headless env supports.
- Isolation transformer, RCD, a logic analyser, a multimeter, a bench supply.

## 6. Rollback

The BlackPill is socketed. To go back: remove the adapter, reinstall the
BlackPill with the Gaggiuino release firmware (binaries from the Releases page of
`Zer0-bit/gaggiuino`; the `main` branch has no source, L-043), reconnect the
Nextion to J1. Keep the original BlackPill untouched while developing.

## 7. Where the effort is (ranked, no time estimates)

1. Square display driver (Phase 6): new driver plus detection plus board JSON, and
   the only part that needs vendor-specific panel init.
2. Adapter hardware (Phase 2): small, but a first-time design on a board that
   carries mains.
3. ADS1015 handling (Phase 3.5): trivial if the chip is swapped, moderate if
   patched.
4. Config, registration and env (Phase 3.1 to 3.3): small.
5. Everything else is verification.
