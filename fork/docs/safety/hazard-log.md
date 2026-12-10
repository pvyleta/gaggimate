# Hazard log

What can go wrong on the machine and what stops it. For now the former ledger's risks (R-), one per heading, as they stood; #211 turns this into a structured hazard log.

### R-02

- **Severity:** High
- **Status:** Closed: the boot check identified an ADS1015 and the ADC ran at 500 SPS with no errors at idle (L-155).

ADC mismatch: the board is expected to carry an ADS1015 (L-041), stock GaggiMate expects an ADS1115 (L-120).

**Mitigation:** Firmware patch (D-07, L-127); the STM32 env builds for the ADS1015. If U4 reads ADS1115, drop `-DGM_ADC_ADS1015` from that env.

### R-03

- **Severity:** Medium
- **Status:** Idle on the bench (T-12): 500 SPS, 0 errors over minutes; 1 or 2 stalls of 10 ms or more during start-up only (L-155). Recheck under pump and heater load (T-14). Since T-72 (L-199, not yet on the machine) a stuck bus is recovered and a stale reading stops a pressure or flow target instead of being regulated on.

I2C timing: 10 k pull-ups and a TXS0102 on the path (L-017) against GaggiMate's 400 kHz and 500 SPS schedule.

**Mitigation:** Watch for ADC errors in the log. Lower `adcRates` in the config or the I2C clock if the bus is marginal (both software).

### R-04

- **Severity:** Medium
- **Status:** BENCH. 2026-12-08: the start-up count read 0 Hz once, mains at that boot unknown (L-172); at a power-on on mains it read 99 and 100 Hz (L-180, T-36 done).

Pump dimming on the wrong zero-cross timing could chop the pump badly or fire the triac at the wrong phase.

**Mitigation:** The last PSM constructor argument is 6 in Gaggiuino and 4 in GaggiMate: start there and tune. Optional: capture PA0 on a logic analyser (MAINS rules, mains-test-rules.md section 3).

### R-05

- **Severity:** Medium
- **Status:** Done in firmware, not run

Board detect: no config match means an endless reboot (L-112).

**Mitigation:** Done in firmware (D-08, L-128): fixed config plus a hardware check (L-129). A wrong or miswired board ends in a logged restart loop. On the STM32, `main.cpp` drives the four outputs low before anything else.

### R-07

- **Severity:** Medium
- **Status:** Firmware part done; with the bootloader (T-30), outputs driven low within microseconds of reset, VERIFIED over SWD from 2 ms on, BENCH before that

Boot-time pin states: after reset the STM32 pins float until the firmware sets them (PA15 is JTDI with a pull-up). PA15, PA8 and PC13 have pull-downs on the board, PA1 (pump) has none (L-032), and the driver stages were not analysed. The same window exists under Gaggiuino.

**Mitigation:** `setup()` drives heater, SSR2, pump and valve low first (stm32-port.md). A fault or a clock that fails to start before `setup()` now also drives them off (T-04, L-143). Since T-30 (2026-12-07, L-168) the bootloader drives the four outputs low as push-pull outputs within its first 34 instructions after every reset, so the window shrinks from the C runtime and core start-up to a few microseconds; read over SWD on the board, outputs low from 2 ms after a reset. This holds only while the bootloader is flashed. Bring-up is done with mains unplugged, so nothing can switch a load.

### R-08

- **Severity:** High
- **Status:** Standing

Mains safety: the board carries mains. A firmware fault could leave the heater on.

**Mitigation:** Keep the controller's boiler temperature cut-offs (over 170 C and sensor errors, L-101; the BlackPill's heater-not-rising stop, L-198, is built but off since 2026-12-09, D-T95-1) and its link-loss logic unmodified. All bring-up with mains unplugged. First mains runs attended. Probing the board with mains on needs an isolation transformer and RCD. Keep the machine's independent thermal cutout.

### R-09

- **Severity:** Low
- **Status:** Info

Licence: GaggiMate firmware is CC BY-NC-SA 4.0. Distributing a derivative must stay non-commercial and share-alike. The fork is public.

**Mitigation:** Personal use is fine.

### R-10

- **Severity:** Low
- **Status:** BENCH

The Eagle V3 file is marked WIP and the real board may differ (L-004).

**Mitigation:** The pin map agrees with the legacy Gaggiuino firmware (L-040), and the board runs Gaggiuino today. The current closed Gaggiuino firmware's pins were not seen. Bring-up checks each input and output.

### R-16

- **Severity:** High
- **Status:** Open. Fault paths, task watchdog, diagnostics and post-mortem done, not run. T-27 fixed autotune watchdog starvation (L-163) and was verified on mains 2026-12-07: full tune, heater mark gap 1 s, no reset; heater stack 1,780 B free after the tune (L-167); no pump or steam run yet

STM32 port run-time behaviour is unproven: ADC scheduling on a 16-bit timer, task stack sizes copied from the ESP32, a 1 KB interrupt stack, several tasks writing USB CDC (made safe by T-17: one writer at a time, never waiting), the UART receive path (the OTA receiver and its task are gone since T-07, L-150), and a watchdog that only proved the loop task runs (stm32-port.md sections 6 and 7).

**Mitigation:** Fault paths done in firmware (T-04, 2026-12-06): every fault, `Error_Handler`, failed `configASSERT`, stack overflow (now checked), failed allocation and `abort()` drives the four outputs off and stops (L-143); since T-15 (2026-12-06, L-151, L-152) the 32 unused interrupt vectors end in the stop too, and every stop is recorded in the RTC backup registers after the outputs are off and reported with the reset cause when a terminal opens the port, so a stop during T-12 no longer shows only as a restart; a test build (`-DGM_STM32_TEST_FAULT`) faults on purpose. Task watchdog done in firmware (T-05, 2026-12-06, L-147): loop, heater, thermocouple, ADC and pump tasks must each mark within 1 to 2 s or the supervisor drives the outputs off and lets `IWatchdog` reset the chip; only the supervisor reloads it. The log never waits for the USB host (T-17, 2026-12-06, L-149): a line that does not fit the transmit queue is dropped and counted. Since T-61 (2026-12-08, L-186) a null-pointer read, an integer division by zero, a call into RAM and a stack overflow into a 32 B MPU guard (main stack, running task) fault at once and end in the stop, and MemManage, BusFault and UsageFault have their own vectors; built, host- and sim-tested, not run. Bring-up diagnostics done in firmware (T-06, 2026-12-06, L-148): a low-priority task logs every task's least free stack, the heap, the main stack margin, ADC conversions, late wake-ups and stalls, and the longest gap between each watched task's marks, every 10 s, without waiting for USB (faults-and-watchdog.md section 10); T-12 reads them on the bench and sizes the stacks and the task timeouts from them.

### R-17

- **Severity:** Medium
- **Status:** Fixed in firmware (built, not run); the release script exists (dry-run checked), waiting for the owner to publish (Q-15). 2026-12-08: releases come back (D-17); T-34 readied the release script for them (L-177); SQ-05 stage 2 installs the first one off mains

A firmware update started from the web UI breaks the drop-in: the display would flash the stock headless image (wrong UART and SD pins for this module, link lost), and a controller update cannot install on the STM32 (L-138).

**Mitigation:** Owner's choice (2026-12-06): updates over USB only, no release for now (Q-15), Actions off on the fork (T-16). Fixed in firmware by T-02 (L-145): the n16r8 build follows the fork's releases, downloads `display-headless-n16r8-firmware.bin` and never offers, reports or attempts a controller update. The fork has no release yet, so nothing is offered; `fork/scripts/release/release_fork.sh` (T-03, L-146) can publish one once the owner tags it. Until a release exists and the owner has tried an update with the controller link unplugged, keep flashing both boards over USB.

### R-18

- **Severity:** Low
- **Status:** Closed (T-12): STM32F411CE read over SWD, Gaggiuino ran it from a 25 MHz-only PLL setting, and GaggiMate's USB enumerates (L-155).

The env assumes the WeAct board: STM32F411CEU6 and a 25 MHz crystal (L-139). The owner's BlackPill is an STM32F411 from the official Gaggiuino distribution (L-003), so a match is likely; the crystal was not read.

**Mitigation:** If USB does not enumerate or the link baud is off at bring-up, read the crystal. An 8 MHz crystal needs `-DARDUINO_BLACKPILL_F411CE_8M` (untested).

### R-19

- **Severity:** Low
- **Status:** **Failed at T-13** with a card in: `sdmmc_init_ocr: send_op_cond (1) returned 0x107` (L-157). Owner reports past cabling trouble with this reader. Open: cabling, or SPI mode (T-21). History is on flash meanwhile.

The SD breakout is wired for SPI mode and read through SD_MMC in 1-bit mode (L-135). That may not work.

**Mitigation:** If it fails, GaggiMate keeps shot history on internal flash. Reading the card in SPI mode would be a software change.

### R-20

- **Severity:** Low
- **Status:** Closed (T-13): link up on UART with TX 17, RX 18 at 460800 baud (L-157).

The UART roles on the module (GPIO17 = TX) are derived, not read (L-134).

**Mitigation:** If the link does not come up on UART, swap `GM_HEADLESS_UART_TX_PIN` and `_RX_PIN` in the env.

### R-21

- **Severity:** Medium
- **Status:** **Accepted by the owner (2026-12-06):** no backups (T-11 skipped). A rollback means flashing a current Gaggiuino release to the BlackPill and reinstalling the headless module with the loader, as first done (L-135), and re-entering Wi-Fi.

Rollback depends on the Gaggiuino files and on the module's loader. The loader README warns about flash encryption on official modules (L-134); the owner's module is not official.

**Mitigation:** Before the first GaggiMate flash: back up the module's full flash with esptool, keep the exact Gaggiuino STM32 and ESP32 files in use now (Q-13).

### R-22

- **Severity:** Low
- **Status:** Closed in firmware (T-17, built, not run); confirm on the bench that a paused terminal leaves the controller running

Before T-17, a USB terminal that stayed open but stopped reading stalled the control tasks' log calls (`gm_log` spun on a full 127-byte transmit queue, L-149) and the task watchdog then stopped the controller and reset the chip. It would have looked like a fault during T-12 and T-13.

**Mitigation:** Still worth doing to lose no lines: capture the bench log with a reader that always drains (for example `python -m platformio device monitor` or a script writing to a file), do not pause the output, and close the terminal when not in use; the clean fix was T-17 (2026-12-06, L-149): `gm_log` now drops a line that does not fit the queue and counts it (`ldrop`), as the diagnostics do. What remains is lost log lines, not a stalled task; a burst from the loop task, the `S` dump, is held and sent over later passes since T-18 (L-153).

### R-23

- **Severity:** Low
- **Status:** Closed for the controller side (2026-12-07, L-167): about 10 minutes on mains with autotune and a heat-up, no dropped frames, missing frames or lost lines. The module's own frame counter (COM3 log) was not read.

SQ-03 (T-25) puts the controller's log on J1 next to the control protocol. A log frame could delay a protocol frame, and a send that waited for room would stall the controller's pump task.

**Mitigation:** Log frames only after the protocol's own sends in each pump pass, at most 240 B of text per 50 ms (a tenth of the link at 460800), and only when USART2's transmit buffer has room for the whole frame (`availableForWrite()`), so the pump task never waits on one; a protocol frame waits at most one log frame (about 5 ms at 460800, 21 ms at 115200). Lines enter the ring under BASEPRI with a bounded copy and never wait. All behind `-DGM_REMOTE_LOG` in two envs (L-161).

### R-24

- **Severity:** Medium
- **Status:** Fixed in firmware (T-69, 2026-12-09), not on the machine

A latching brew or steam rocker left on counted as a new press when the controller link came up, so a controller restart (task watchdog, a fault, a brown-out, an update through the module) woke the machine from Standby into Brew or Steam with nobody there, and at power-on with startup mode Brew it may start a shot (L-194). Upstream has the same code; the fork adds causes of a controller restart.

**Mitigation:** T-69, widened by T-96 (L-T96-1): on the module, behind `-DGM_SWITCH_RESYNC` (`display-headless-n16r8`), every report of a rocker on within 5 s of a link-up is its state, not a press, and it acts once it has been off and on again after the window. One bench power-up (2026-12-09) still started a shot before T-96, because the controller reported the rocker off first and on 1.3 s later. Bench steps in T-69 (#161).

### R-25

- **Severity:** High
- **Status:** Fixed in firmware, built, host-tested and sim-tested (2026-12-09); not on the machine

The pump's gate stays on when the zero-cross edges stop while mains reaches the triac (a failed detector part, an open joint on PA0): PSM writes the gate only at an edge, so Standby, the end of a shot, the link-loss stop and the thermal shutdown did not switch the pump off (L-196). Upstream has the same gap.

**Mitigation:** T-71: a zero-cross watchdog cuts the gate within 27 ms of the last edge and latches error 64; off commands cut the gate at once. A gate path stuck on in hardware is outside what firmware can do.

### R-26

- **Severity:** High
- **Status:** Open (Q-16)

Every boiler temperature cut-off reads one thermocouple. A reading that still rises with the heater, but too little or offset, passes the cut-offs (over 170 C, sensor errors, and the heater-not-rising stop of L-198 while it is on) while the boiler overheats: a thermocouple resting loosely on the boiler, its wires shorted together close to it, an amplifier with a large offset, or one hanging in the warm air next to the boiler that climbs 0.1 C/s or more.

**Mitigation:** The boiler's thermal fuse is the stop that does not depend on the reading (Q-16); it is rated 180 C on this machine. The module's standby timeout (15 minutes by default) ends heating with nobody there. L-198's heater-not-rising stop would catch a reading that does not respond at all (stuck, cooling, the heater without mains), but it has been off since 2026-12-09 (D-T95-1, R-T95-1).

### R-T95-1

- **Severity:** High
- **Status:** Open (accepted by the owner, 2026-12-09, D-T95-1)

With the heater-rise check off, a thermocouple that comes off the boiler, or whose wires short together away from the tip,
reads a valid room temperature, and the PID holds the heater at 100 % with nothing to stop it: the over-temperature cut-off
(a reading above 170 C) and the sensor-error count never see the boiler heat up (R-26, T-77). A machine on mains in that
state heats until the boiler's thermal fuse opens or the module's standby timeout ends the heating (15 minutes by default,
and it can be off).

**Mitigation:** the thermal fuse, rated 180 C on this machine (Q-16; the owner's reading, not seen by an agent). It sits
above the 170 C software cut-off, so it is the last stop, and a fuse that opens has to be replaced. Stay near the machine
while it heats. The check can be turned on again (D-T95-1).
