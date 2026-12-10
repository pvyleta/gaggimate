# PLAN: GaggiMate on the Gaggiuino PCB v3, as a drop-in software swap

How to get from "firmware builds" to "the espresso machine runs GaggiMate on the hardware it
already has". Evidence lives in [LEDGER.md](LEDGER.md) (IDs like L-135, R-16 are its files in `fork/docs/ledger/`),
the controller build in [STM32-PORT.md](STM32-PORT.md), current state and next actions in
[HANDOVER.md](HANDOVER.md). The work is cut into one-session agent tasks in
[GitHub Issues](ISSUES.md); the old task IDs (T-NN) given with each phase below are in the issues' titles. Ideas set aside
are issues labelled `shelved`.

As of 2026-12-07. Both boards run GaggiMate on the owner's machine, which has also run on mains (L-159). The staged mains tests remain deferred, and the T-27 autotune fix is built but still needs its on-machine check.

## 1. Goal and non-goals

**Goal (D-11).** Run GaggiMate on the owner's existing Gaggiuino hardware by changing
firmware only:

- the official Gaggiuino PCB v3 (socketed BlackPill), unchanged;
- its STM32F411 BlackPill (from the official Gaggiuino distribution), unchanged, running the
  GaggiMate controller through the STM32 port;
- the generic ESP32-S3 N16R8 headless module on J1 (not an official E177), unchanged, running
  GaggiMate's headless display firmware;
- no cable, connector or component changes. The swap is reversible by flashing Gaggiuino back.

Not fitted on this machine, and not needed: a hardware scale, a ToF sensor, an LED controller
(L-140).

**Rule that follows from it.** If a step turns out to need a hardware or cable change, it is
out of scope: record it as a blocker in the ledger instead of doing it.

**Non-goals.** A touch display, any ESP32 board in the BlackPill socket, changes to the
board, upstreaming (issues labelled `shelved`). Running Gaggiuino and GaggiMate side by side: the two
firmwares do not talk to each other (L-134), so both boards change together.

## 2. Target architecture

```
  Gaggiuino PCB v3 (unchanged: triac pump, valve SSR, SSR outputs, zero-cross,
                    MAX31855, ADS1015 on I2C1, 5 V PSU)
     |
     |  BlackPill STM32F411 in its socket (unchanged)
     |    GaggiMate CONTROLLER firmware, STM32 port   env:controller-stm32-blackpill
     |    heater, pump, valve, sensors, safety logic; logs on the BlackPill's USB-C
     |
     |  J1, the existing cable: 5 V, TX, RX, GND
     |  USART2 (PA2/PA3) <-> GPIO18/GPIO17, 460800 baud, COBS + CRC-16
     v
  Generic ESP32-S3 N16R8 headless module (unchanged wiring, SD breakout on GPIO10..13)
       GaggiMate DISPLAY firmware, headless           env:display-headless-n16r8
       Wi-Fi, web UI, profiles, shot history; no screen
```

Evidence: L-100 to L-107 and L-136 (two firmwares, UART link, headless), L-134 and L-135
(the module and its wiring), L-137 (the STM32 build), section 8 of the ledger (pin map).

## 3. Rules that apply to every phase

1. **Mains is lethal.** All bring-up (phases 4 and 5) happens with the machine unplugged
   from mains, so no load can switch. Probing the board while mains is applied needs an
   isolation transformer, an RCD, an insulated work area and a second person aware. Never
   touch the board while it is powered from mains.
2. **Do not weaken safety code.** Leave the controller's boiler temperature cut-offs and its
   20 s link-loss stop untouched (R-08). GaggiMate calls its cut-offs "thermal runaway", but
   they stop the heater only on a reading above 170 C or a failing sensor; on the BlackPill
   the fork adds a stop for a heater at full output whose boiler does not warm (T-77), which the owner shelved and switched off on 2026-12-09 (D-T95-1).
3. **No hardware or cable changes** (section 1). Unplugging and replugging a connector for a
   test, or lifting the BlackPill out of its socket to flash it, is fine.
4. **Updates of the module over Wi-Fi only from the fork's own releases, with no process
   running.** The rehearsal is done: SQ-05 stage 2 installed a release off mains (L-179).
   The module may update from a release with Update in the web UI or the app (owner,
   2026-12-08, LEDGER D-17), and an agent may install a release or a test build with
   `fork/scripts/bench/gm.py update` while the machine is on mains (owner, 2026-12-08, D-19;
   AGENTS.md hard rule 5, which keeps for the owner's yes any build that changes the
   controller, the J1 link or the module's process code, read from the diff, D-T80-1). Either brings
   the controller along (SQ-02). USB (COM3) and the ST-Link stay the fallback. R-17 is
   fixed in firmware (T-02).
5. **Keep the firmware diff small and isolated** (build flags, the shim under `fork/stm32/lib`,
   per-env pin flags) so rebasing on `upstream/master` stays cheap.
6. **One thing at a time.** Each phase has a gate. Do not start the next phase until the
   gate passes.

## 4. Phases

Legend: `[ ]` open, `[x]` done. **O** = owner (needs the machine), **A** = an agent can do it
from the repo.

### Phase 0: Repo and tooling (done)

- [x] A: Fork, shallow clone, `upstream` remote (D-06). PlatformIO Core installed; run it as
  `python -m platformio` (not on PATH).
- [x] A: Baseline builds: stock `controller` 735,153 B flash, 61,812 B RAM; stock
  `display-headless-8m` 2,283,173 B, 82,652 B.
- [x] A: `env:controller-stm32-blackpill` builds: 157,012 B of 524,288 B flash, 24,460 B of
  131,072 B RAM (L-137, rebuilt 2026-12-06 with the T-04 fail-safe, the T-05 watchdog, the T-06
  diagnostics, the T-17 non-blocking log, the T-07 cleanups, the T-15 post-mortem and the T-18
  paced status dump).
- [x] A: `env:display-headless-n16r8` builds: 3,085,341 B flash (3,081,789 B after T-02), 83,124 B RAM with the
  virtual scale and the real web UI (786,236 B bundle) (L-135, L-141, L-144, rebuilt
  2026-12-06 by T-01; 2,294,425 B with the empty stub).
- [x] A: ADS1015 patch (D-07), fixed board selection with a hardware check (D-08, L-128,
  L-129), 18 host tests for the check (run through `pio test -e native` since T-09).

### Phase 1: Look at the machine (no flashing, no power) — T-10

- [ ] O: Read the ADC marking on U4: ADS1015 or ADS1115 (Q-01, R-02).
- [ ] O: Check that the BlackPill's USB-C and its BOOT0 and NRST buttons can be reached with
  the board installed (Q-12).
- [ ] O: Note the pressure transducer range set in Gaggiuino (Q-11) and what is on J9 SSR2
  (Q-05).
- [ ] O: Confirm the headless module's wiring matches L-135 (UART on GPIO17/18, SD breakout on
  10 to 13). Check by pin, not by wire colour (L-134).
- [ ] O: Collect the Gaggiuino files in use now: the STM32 release and the headless images
  (Q-13). Note their versions.

Gate: Q-01 and Q-13 answered.

### Phase 2: Software to finish before the first flash — T-01 to T-09

- [x] A: Build the web UI (`scripts/build_webui.sh`, Node per `.nvmrc`) and rebuild
  `display-headless-n16r8`, so the module serves a real UI (L-136). T-01, done 2026-12-06
  (L-144): Node v26.13.1, 3,085,341 B flash.
- [ ] A: If U4 is an ADS1115, drop `-DGM_ADC_ADS1015` from `env:controller-stm32-blackpill`
  (part of T-10).
- [x] A: Fix R-17 in firmware (T-02, done 2026-12-06, L-145; built, not run): point the module's update check at the fork's own releases and turn off
  controller updates, so a click cannot flash the stock headless image or push an ESP32 image
  at the STM32. Done: a way to publish fork releases (T-03, `fork/scripts/release/release_fork.sh`, steps in
  RELEASES.md section 4; dry-run checked, nothing tagged or published). The owner decided
  against tags and releases (D-14, 2026-12-07): both boards are flashed over the ST-Link and USB. D-17 (2026-12-08)
  brought releases back: T-34 (2026-12-08, L-177) readied the script for them, with the controller inside the module
  image and a nightly mode; SQ-05 stage 2 publishes and installs the first one.
- [ ] A: Code the STM32 port still owes (STM32-PORT.md section 7, R-16). Needed **before
  phase 4**:
  - [x] force heater, pump, valve and SSR2 off in the fault paths (T-04, 2026-12-06, L-143;
    not run on the chip);
  - [x] a watchdog that checks the control tasks, not just the loop (T-05, 2026-12-06, L-147;
    not run on the chip);
  - [x] stack, heap and ADC timing logging for phase 4 (T-06, 2026-12-06, L-148, STM32-PORT.md
    section 10; not run on the chip);
  - [x] the log never waits for the USB host: a line that does not fit the queue is dropped and
    counted (T-17, 2026-12-06, L-149; not run on the chip);
  - [x] optional: drop the dead UART OTA receiver, fix the `Wire1.begin` warning and the USB strings
    (T-07, 2026-12-06, L-150; not run on the chip);
  - [x] keep why the controller stopped across the reset and report it with the reset cause; unused
    interrupt vectors end in the fail-safe; a test build faults on purpose for phase 4 (T-15,
    2026-12-06, L-151, L-152, STM32-PORT.md section 11; not run on the chip);
  - [x] the serial `S` status dump goes out over several loop passes, so a terminal gets all of it
    and no task waits (T-18, 2026-12-06, L-153; not run on the chip).
  - [x] the heater task marks itself alive inside each approximately 1 s autotune control cycle, so the 2 s watchdog does
    not reset the controller during the initial heater-off baseline (T-27, 2026-12-07, L-163; verified on mains the same
    day, L-167).
- [x] A: Weight targets without a scale from the pump flow estimate: the virtual scale is
  enabled in the module's build (T-08, L-141, D-12).
- [x] A: Optional: run `pio test -e native` with a host compiler (T-09, 2026-12-06, L-129): WinLibs GCC 16.2.0 from
  winget; 14 of 15 suites pass (185 test cases); `test_ota_loadtest` needs POSIX sockets and does not build on Windows.

Gate: T-01, T-02, T-04 to T-07 and T-17 done; both builds rebuilt; stock `controller` still
735,153 B.

### Phase 3: Backups — T-11

- [ ] O: Back up the headless module's full 16 MB flash with esptool before the first write.
  Unplug the J1 cable at the module while it is on USB (many dev boards tie USB 5 V to their
  5 V pin).
- [ ] O: Keep the Gaggiuino files from phase 1 next to the backup.
- [ ] O: Optional: read the BlackPill's flash over DFU. It may be read-protected; the
  Gaggiuino release file is the fallback.

Gate: a restore path exists for both boards (section 6).

### Phase 4: Controller bring-up, mains unplugged — T-12

Machine unplugged from mains. Power from the BlackPill's USB-C. Whether that also feeds the
board's 5 V rail (and so the MAX31855, the ADC and the J1 5 V) is UNVERIFIED: check with a
meter at J1 pin 1. If it does not, a bench 5 V supply clipped to a 5 V pin is a temporary
test hookup, not a cable change.

- [x] O: Flash the controller over DFU (STM32-PORT.md section 8). Done over the ST-Link (L-155).
- [x] A/O: The USB log shows `Using Board: Gaggiuino PCB v3 (STM32F411 BlackPill) (hardware
  verified)` and no restart loop. If the check fails, the log line names the check and the
  value (L-129).
- [x] O: Thermocouple plausible at room temperature; unplug it and confirm a sensor fault. (22.25 C; the unplug test was skipped by the owner.)
- [x] O: Pressure about 0 bar open to air (0.5 V from the transducer). (0.00 bar, clamped at 0; the 0.5 V itself is not visible.)
- [x] O: Brew and steam switches register.
- [x] O: The log reports no hardware scale detected (none is fitted, L-140).
- [ ] A/O: Read stack high-water marks, free heap and ADC timing from the log (the `[diag]`
  lines, STM32-PORT.md section 10), then size the stacks (R-16). (Idle values read; sizing waits for brew, steam and link-loss paths.)

Gate: the controller boots clean, every input reads correctly, stacks have margin.

### Phase 5: Display link bring-up, mains unplugged — T-13

- [x] O: Flash `display-headless-n16r8` to the module over USB (J1 cable unplugged at the
  module while flashing).
- [x] O: Replug J1. The link comes up on UART: the web UI (AP `4.4.4.1` on first start, login
  on the module's serial log) shows live temperature and pressure. If not, swap the UART TX
  and RX flags (R-20).
- [x] O: Set the pressure transducer range (Q-11) and the alt relay function (Q-05). (12 bar; None.)
- [x] O: SD card: does shot history land on the card (R-19)? If not, it stays on flash. (No: the card does not start; T-21.)
- [x] O: Pull J1 while running and confirm from the controller log that heater, pump and valve
  are stopped after 20 s (L-136). (Module held in reset instead of pulling J1: heater off after 19.9 s, L-157.)

Gate: live data in the web UI over the wired link, and link loss stops the outputs.

### Phase 6: Mains, staged — T-14

Machine closed and assembled, water in the tank and boiler, someone at the plug for every
first run. Phase 2's owed safety code must be in.

1. [ ] O: Confirm an independent thermal cutout in the machine protects the boiler regardless
   of firmware.
2. [ ] O: Power on. Heater reaches the target and holds it; pump and valve stay off.
3. [x] O: With the boiler below 50 C, run PID Autotune (T-27): about 6 s of heater-off baseline, then full power, no
   `task-stall` reset, and either valid saved gains or the explicit autotune-failed UI. First run the no-mains output and
   watchdog check in T-27 (#119) after flashing. (2026-12-07, L-167: from 28.8 C, full power after the flat cycles, no reset,
   gains saved; the owner skipped the no-mains check.)
4. [ ] O: Brew with no coffee, short. The valve opens, pressure follows the profile, the pump
   does not chop badly. Tune the last PSM argument if needed (L-122, R-04).
5. [ ] O: Steam cycle.
6. [ ] O: Fault injection, one at a time: unplug the thermocouple (heater must cut), unplug J1
   (everything off within 20 s), unplug the pressure sensor.
7. [ ] O: Optional, only with an isolation transformer and RCD: capture PA0 on a logic analyser
   to confirm the zero-cross polarity and the `FALLING` edge (L-015, R-04).
8. [ ] O: A full shot with a profile.
9. [ ] O: Weight-target shots into a cup on a kitchen scale: compare with the virtual scale
   (L-141).

Gate: every fault injection ends in a safe state, and a normal shot works.

## 5. Tools needed (nothing to buy)

- A PC with PlatformIO (installed), Node for the web UI build, a USB-C cable.
- DFU access to the BlackPill: `dfu-util` through PlatformIO (on Windows it usually needs the
  WinUSB driver), or STM32CubeProgrammer as used for Gaggiuino.
- esptool for the module (comes with PlatformIO's ESP32 platform).
- A multimeter. A logic analyser and an isolation transformer only for the optional step 6.6.

## 6. Rollback

1. BlackPill: flash the Gaggiuino STM32 release file kept in phase 1 over DFU, the same way it
   was installed.
2. Module: write the phase 3 full-flash backup back with esptool. That a raw restore brings
   the third-party Gaggiuino loader back is likely but UNVERIFIED; read the loader's README
   before erasing anything.
3. No cable was changed, so nothing else is needed.

## 7. What is left, ranked (no time estimates)

1. Run-time behaviour of the STM32 port (R-16): the T-27 autotune bench first, then the remaining load and fault checks.
   The build and host tests prove fit and the heartbeat mechanism, not a physical tune.
2. The web UI update path (R-17): fixed in firmware (T-02); the release script exists (T-03);
   the owner still has to publish a first release and try an update on the bench.
3. Facts only the machine can give: U4, the BlackPill's chip and crystal, the transducer range.
4. Everything else is verification.
