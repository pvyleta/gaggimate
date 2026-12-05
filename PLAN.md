# PLAN: GaggiMate on the Gaggiuino PCB v3

How to get from "research done" to "espresso machine running GaggiMate on the
Gaggiuino v3 board with a square touch display". Evidence lives in
[LEDGER.md](LEDGER.md) (IDs like L-120, R-02 refer to it). Current state and
next actions are in [HANDOVER.md](HANDOVER.md).

As of 2026-12-05. Phases 0 and 3 are done in software: the stock envs and the new
`controller-gaggiuino-v3` env compile. Nothing has run on hardware, and the pin map
is still unverified (R-10). Code blocks in later phases are **drafts**.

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
5. **Keep the firmware diff small and isolated** (new config, new env, small
   `#ifdef` patches such as board selection and the ADC chip, new driver). It keeps
   rebasing on `upstream/master` cheap.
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

Purpose: carry an ESP32-S3 module in the BlackPill footprint and route its GPIOs per
LEDGER 7. Details, the pin table and open items are in [ADAPTER.md](ADAPTER.md).

- [x] A: Search for an existing ESP32-S3 board in the BlackPill footprint (Q-04).
  Found: **RedPill for GaggiaBoard V2/V3** (PCBWay, CC BY-SA 3.0, ESP32-S3-MINI-1-N8).
  Its schematic follows the GaggiMate Pro pin table, except that the display UART is on
  IO44/IO43. The controller config was corrected to match (L-130). Proposed route: order
  it (D-09, owner's call).
- [x] A: The adapter spec and pin table are in ADAPTER.md. A custom adapter (route B in
  that file) must include:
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
  - no board-detect divider: the firmware skips detection (D-08), so GPIO11 and GPIO40
    need no routing. Leave them unconnected;
  - no routing on GPIO 33 to 37 (octal PSRAM).
- [ ] O: Order or build the adapter. An ADS1115 is only needed if U4 is replaced
  (R-02); the firmware now also supports the ADS1015 (Phase 3.4, D-07).
- [ ] O: Optional chip route: replace U4 with an ADS1115 (check the footprint is the
  same package first) and build `controller-gaggiuino-v3-ads1115`.

Gate: on the bench with no mains, the adapter in the socket shows the right
voltages on 3.3 V, 5 V and the signal pins, and USB does not back-feed.

### Phase 3: Controller firmware

Implemented and compiled on 2026-12-05 (uncommitted, see HANDOVER). Everything
sits behind the `GAGGIUINO_V3` build flag, so stock boards are unchanged.

1. **Board config.** `GAGGIUINO_V3_ESP` is at the end of
   `lib/GaggiMateController/src/ControllerConfig.h`: ID 7 (unused, see item 3), GPIOs identical to
   `GM_PRO_REV_11` (LEDGER 4.3 and 7) except the display UART, which is on GPIO44 (RX)
   and 43 (TX) to match the RedPill (L-130, ADAPTER.md), with the SoftWire bus on those
   pins disabled. Each pin is commented with its BlackPill net.
   It sits inside `#ifdef GAGGIUINO_V3` on purpose. A namespace-scope `const`
   holding a `std::string` is constructed at boot even when nothing uses it, and an
   unguarded copy added 436 B of flash and 320 B of RAM to every stock build (L-125).
   `ext1` to `ext3` (GPIO 1, 2, 8) are not used by the V3 hardware. With nothing
   attached `detectAddon()` probes an empty I2C bus and finds no addon (from reading
   the code, not from running it). On the RedPill these pins do reach J27 and J5 on the
   main board, so keep those connectors empty (R-13).
2. **Build env.** `[env:controller-gaggiuino-v3]` in `platformio.ini` extends
   `env:controller` and adds `-DGAGGIUINO_V3` (plus the ADC flag, item 4).
3. **Board detection. Patched, chosen by the owner on 2026-12-05 (D-08).** Under
   `#ifdef GAGGIUINO_V3`, `detectBoard()` in `GaggiMateController.cpp` sets
   `_config = GAGGIUINO_V3_ESP`, logs `Using Board: ... (fixed, no autodetect)`
   and returns. The stock detection loop is in the `#else` branch, so it is not in
   the V3 binary. GPIO40 and GPIO11 are never touched and the endless
   reboot of a missing config cannot happen (R-05). The earlier `registerBoardConfig`
   call in `main.cpp` became redundant and was removed, so `main.cpp` is stock again.
   Update, same day: after that the owner asked for a software check of the board,
   so `detectBoard()` now also verifies the hardware (`GaggiuinoV3Check.cpp`, decisions
   in `BoardCheck.h`, L-129): a MAX31855 with three steady, well-formed frames, and the
   ADS1x15 the build was compiled for, told apart by conversion time at the slowest
   rate. Three tries, then log and restart. It cannot prove identity (a GaggiMate Pro
   with an ADS1115 passes the `-ads1115` env, which is harmless: same pin map). Hardware divider routes (ID 7 divider, or ID 4 to pose as
   a Pro Rev 1.1) are no longer needed and were dropped.
4. **ADC. Route (b), patch the firmware, chosen by the owner on 2026-12-05 (D-07).
   Implemented and compiled** (R-02). Route (a), fitting an ADS1115, stays possible.
   - `ADSAdc.h` picks the chip with `-DGM_ADC_ADS1015`; without it the code is the
     stock ADS1115 path. For the ADS1015: class `ADS1015`; `ADC_STEP` =
     6.144 / 2047 (the library shifts the 16-bit register right by 4, so full scale
     is 2047 counts); data-rate code 3 (920 SPS, about 1.09 ms). Code 3 was picked
     because it finishes inside the unchanged `ADC_CONVERSION_WAIT_US` (1400 us) the
     way the ADS1115's 860 SPS does. Code 7 would be 3300 SPS. (L-127)
   - `PressureSensor` is untouched: its floor and range come from `ADC_STEP`.
   - `[env:controller-gaggiuino-v3]` builds the ADS1015 variant.
     `[env:controller-gaggiuino-v3-ads1115]` is for a board whose U4 was replaced.
     **Use the env that matches the chip on U4** (Phase 1, Q-01). A mismatch fails
     at run time: an ADS1115 at the ADS1015's code 3 runs at 64 SPS, so conversions
     miss the wait and the driver logs errors.
   - Cost: pressure resolution falls from about 0.0005 to about 0.012 bar per count
     (4 V span, 1333 counts for 16 bar). The pressure filter's measurement noise is
     0.01, that is (0.1 bar)^2, so this sits well below it.
5. **Unit tests.** The board-check decisions are in `BoardCheck.h` with 18 tests in
   `test/test_board_check/` (L-129). `pio test -e native` itself cannot run here: there
   is no host `gcc` or `g++` (all suites ERRORED at the build step), and PlatformIO's
   only MinGW package is GCC 4.9, too old for `-std=c++17`. Instead each suite was
   compiled with a `ziglang` (clang) install in the scratchpad, using the native env's
   flags and include paths, and run: `test_board_check` and 7 of the 8 older suites
   pass (2026-12-05). `test_ota_loadtest` needs POSIX sockets and does not build on
   Windows. Run `pio test -e native` on a machine with a host compiler to close the
   gate through PlatformIO itself.

Results on 2026-12-05 (PlatformIO, `python -m platformio run`):

| Env | Result | Flash | RAM |
|---|---|---|---|
| `controller` (stock) | SUCCESS, identical to the Phase 0 baseline | 735,153 B | 61,812 B |
| `controller-gaggiuino-v3` (ADS1015) | SUCCESS, no warnings (with hardware check) | 728,665 B (21.8%) | 62,644 B (19.1%) |
| `controller-gaggiuino-v3-ads1115` | SUCCESS, no warnings (with hardware check) | 728,729 B (21.8%) | 62,644 B (19.1%) |

Both v3 binaries contain the board name and the "fixed, no autodetect" log text, and
neither contains the detection loop's text. The stock one is the other way round. The
ADS1015 binary holds only "ADS1015" log text and the other two only "ADS1115". The
96 B between the two v3 envs is the longer env name, which is embedded in the binary
as build paths (13 times). It is not code. The stock result, unchanged after the ADC
and detection patches, shows the default path is untouched.

The v3 binaries are about 10 KB smaller than stock because the detection loop is gone.
Part of that is `analogReadMilliVolts` and the ESP ADC code it pulls in: 22 ADC-related
symbols, 3,652 B, are in the stock ELF and absent from the v3 one (L-128). The rest of
the difference was not traced.

Gate: `pio run -e controller-gaggiuino-v3` builds (**passed**), and the native tests
pass (**passed with a substitute compiler**, 8 of 9 suites; not through `pio test`).
Items 1 to 4 are done in firmware and committed (`a9c05e1`), but nothing has run on
hardware: not the hardware check, not the fixed board selection, not the ADS1015.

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

- [ ] O: Choose the panel (Q-03). Recommended: **Waveshare ESP32-S3-Touch-LCD-4**. Its
  vendor pin table is in the ledger (L-207) and matches the existing Waveshare driver on
  the RGB bus, LCD SPI, I2C and touch INT (L-208), so the driver is a variant of
  `WavesharePanel`. The Guition 4848S040 (L-209) is cheaper but has community data only.
  Before writing the driver, still needed for the Waveshare board: the schematic and the
  vendor example code for the ST7701 init, RGB timing and backlight control (the
  expander pins EXIO1 BL_EN and EXIO4 BLC are not explained on the page), and the touch
  IC model. These are download links on the vendor site, so the owner or a browser
  session has to fetch them.
- [ ] A: Decide the controller link. The 4 inch Waveshare board has no TTL UART:
  GPIO43/44 feed an RS485 transceiver (L-207), and the controller's J1 is TTL. GaggiMate's
  default link is BLE (L-102), which needs no wire, so plan on BLE first. A wired link
  would need free GPIOs on a header (not stated) or an RS485 transceiver on both ends.
- [ ] A: Add `src/display/drivers/<Panel>Driver.{h,cpp}` modelled on
  `WaveshareDriver` (RGB panel, expander if any) and `LilyGoDriver`. Touch through
  SensorLib (GT911 is supported by that library family; confirm the version in
  `platformio.ini`, 0.2.3).
- [ ] A: Only if a wired link is chosen: report the UART pins via `supportsUART()` and
  `getUARTConf()` (`Driver.h`) so the display uses it. Otherwise leave the defaults
  (`supportsUART()` is false) and the display uses BLE.
- [ ] A: Hook into `Controller::setupPanel()` (`src/display/core/Controller.cpp:197-250`):
  new `PANEL_*` value, cache and detection branch (an I2C probe of the touch chip
  works if it does not collide with the AMOLED probe), and the `gaugeSetpointsInside`
  choice.
- [ ] A: New board JSON under `boards/` if the module differs (the LilyGo one is 16 MB,
  `default_16MB.csv`, `qio_opi`).
- [ ] A: New PlatformIO env, for example `[env:display-square480]`, extending `env:display`.
- [ ] O: Check the round-UI layout on a square panel (arcs, corner clipping, the
  position of indicators) and decide whether any cosmetic EEZ changes are wanted.
- [ ] O: Power the display. The Waveshare board takes USB-C 5 V or 7 to 36 V DC on its
  terminal block (buck input, so 5 V does not work there). The Gaggiuino board only has
  5 V (IRM-10-5, a 10 W module), so that means a 5 V feed to the USB-C port, with the
  current checked against the PSU headroom, or a separate supply.
- [ ] A: SD card: the 4 inch board wires the TF slot as MOSI 1, SCK 2, MISO 4 and CS on
  EXIO3, not the SDMMC wiring `installSD()` assumes (L-208). GaggiMate keeps shot history
  on SD, so this needs its own handling or a decision to run without SD.

Gate: UI renders, touch works, and the display drives the controller over its chosen
link (BLE, or a wired UART if one is built).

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
- Resistors for the pump-pin pull-down; a Schottky diode; protection for the HX711
  data lines.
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
3. ADS1015 handling (Phase 3.4): patched in firmware (done); the remaining work is
   checking it against a real chip.
4. Config, board selection and env (Phase 3.1 to 3.3): small, done.
5. Everything else is verification.
