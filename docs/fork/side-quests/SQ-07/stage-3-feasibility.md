# SQ-07 stage 3: can the BlackPill be simulated?

> Moved on 2026-12-08 (stage 4a): the files in `renode/` are now in [`sim-stm32/`](../../../../sim-stm32/README.md), and
> `run_trial.sh` is `sim-stm32/run.sh`, started by `scripts/sim.sh stm32 run`. The report below keeps the old paths.

| | |
|---|---|
| Date | 2026-12-08 |
| Scope | Stage 3 only: the controller side. Stages 1 and 2 (display-sim in WSL2, AGENTS.md) ran in another session. |
| Hardware | None. Nothing was flashed, no COM port or ST-Link was opened, `gaggimate.local` was not touched. |
| Firmware | Unchanged. The trial ran the images that `stm32-bootloader` and `controller-stm32-blackpill-a` build from commit `2974332`. |

Status words as in LEDGER.md: VERIFIED (seen in code, a document or a run), DERIVED (worked out from verified facts),
UNVERIFIED (not checked).

## 1. Verdict

**Yes. Recommended: option A, Renode.** Renode is an open-source simulator for microcontroller boards, made by Antmicro.

- In Renode 1.17.1 on the owner's Windows PC, the real bootloader starts the real slot A image. The controller then gets
  through its hardware check, starts the J1 link and its control tasks, and logs "Initialization done". With no module
  connected, it trips the 20 s link-loss stop. All of this ran at close to real time (35 s of simulated time in 46 s),
  with the firmware unchanged. VERIFIED (trial, section 4).
- It took two small sensor models, which this trial wrote (models/, about 100 and 160 lines of C#), and a few lines of
  platform set-up that Renode's STM32F4 description lacks: the cycle counter, the 96 MHz clocks and the released switches.
  VERIFIED (trial).
- The controller's bytes on J1 reach a program on the PC through a TCP socket. VERIFIED (trial, run 6). So
  `display-sim` can be connected the same way.
- **Stage 5's firmware-update test is reachable, but not with Renode's stock models.** Four of them behave differently
  from the chip in ways that matter for an update: the flash sector table, DMA circular mode, the reset-cause flags and the
  SysTick clock (gaps G1 to G4, section 5). Each can be fixed with a replacement model that Renode compiles at load time.
  Renode itself does not need rebuilding. VERIFIED (Renode source at the 1.17.1 commit); DERIVED (fix sizes).
- **Cost, in agent working days (the owner is not needed at the machine):** stage 4 about 5 to 7 days, stage 5 about 5 to
  7 days. Section 7 breaks this down.
- **Option B** (a host build of the controller) loses its main advantage, simplicity, now that the real image runs in
  Renode at real-time speed. B also cannot test the bootloader, flash, the watchdog or an update. **Option C** (QEMU) is
  ruled out: it has no STM32F411 and, for its STM32F4 boards, no GPIO, flash, I2C, watchdog, RTC, DMA, CRC or USB model.

## 2. What the two images use on the chip

Sources: `src/stm32_bootloader/`, `src/controller/`, `ports/stm32/stm32_compat/src/`, `lib/GaggiMateController/`,
`platformio.ini`, STM32-PORT.md sections 11 and 13, and STM32duino core 4.30100
(`variant_BLACKPILL_F411CE.cpp`). All VERIFIED (code) unless marked.

| Part of the chip | Bootloader (`stm32-bootloader`) | Controller (`controller-stm32-blackpill-a`/`-b`) |
|---|---|---|
| Clocks (RCC) | Stays on the internal 16 MHz clock (HSI) on the way to a slot. The update mode switches to the 25 MHz crystal (HSE: `HSEON`, `HSERDY`, `SW`/`SWS`). Turns clocks on for GPIOA/C, CRC, DMA1, PWR and USART2. | STM32duino's start-up code: crystal 25 MHz, PLL M 25, N 192, P 2, so **96 MHz** (not 100). APB1 48 MHz, so its timers run at 96 MHz. USB 48 MHz (Q 4). |
| Reset cause (`RCC_CSR`) | Reads the reset flags, copies them to BKP18R/BKP19R, clears them (`RMVF`). `decide()` counts a watchdog reset (`IWDGRSTF`) on a trial image as a failed trial (D6). | `gm_postmortem_boot()` reads the cause from BKP18R/19R or `RCC_CSR`. |
| Backup domain (PWR, RTC backup registers) | Sets `DBP`. Writes BKP17R (mode word), BKP18R and BKP19R. | BKP0R to BKP16R hold the post-mortem record. BKP17R = "enter update" before the reset into the update mode. |
| Flash interface | Programs flag words (32-bit). The update mode erases sectors 1 to 5 or 6 to 7 (`SER`, `SNB`, `STRT`) and programs the image. Runs from SRAM, so the link keeps going while an erase stalls flash reads. | `stm32_slots.cpp` programs the slot header's confirm word and resets the data cache (`ACR`). |
| CRC unit | Checks each slot's image CRC. | Computes the image CRC for the slot report. |
| Independent watchdog (IWDG) | Starts it first thing (about 8 s). Sets the longest timeout before it starts a slot. | `IWatchdog.begin()` takes it over. Only the task-watchdog supervisor reloads it. |
| GPIO outputs | Drives heater PA15, SSR2 PA8, pump PA1 and valve PC13 off before anything else. Holds J1 TX (PA2) high. | Same four outputs, driven off first in `setup()`. Core fault blink on PB1. |
| GPIO inputs | none | Brew switch PC14 and steam switch PC15 (pull-up, active low). |
| Software SPI (GPIO) | none | MAX31855 thermocouple on PA6 (CS), PA5 (SCK) and PB4 (MISO). It is bit-banged by the RobTillaart library, not the SPI peripheral. |
| Bit-banged scale | none | HX711 on PB0, PB8 and PB9. |
| External interrupt (EXTI) | none | Zero-cross on PA0, EXTI0, falling edge (PSM library). |
| I2C | none | I2C1 on PB6/PB7: ADS1015 at 0x48 (STM32duino `TwoWire`, interrupt-driven). The boot check times one conversion at the slowest rate to tell an ADS1015 from an ADS1115. |
| Timers | SysTick, free-running and polled, in the update mode. | SysTick (HAL tick and FreeRTOS tick). TIM3 for `esp_timer` (one-shot, microseconds). |
| Cycle counter (DWT) | none | `delayMicroseconds()` spins on `DWT->CYCCNT` (STM32duino `dwt_init`). VERIFIED (trial, run 3). |
| USART2 (J1, 460800 baud 8N1) | Polled TX. RX by **DMA1 stream 5, channel 4, circular**, into a 4 KB ring. | `HardwareSerial`, interrupt-driven, 4 KB RX buffer. |
| DMA | DMA1 stream 5 (above). | none found |
| USB OTG FS | none | CDC serial port: the log and the console. |
| Core (NVIC, SCB) | Sets `VTOR` to the slot. `NVIC_SystemReset()`. Clears every NVIC enable and pending bit. | `NVIC_SystemReset()` (restart, update). Fault status registers (`CFSR`, `HFSR`, `MMFAR`, `BFAR`) in the fail-safe. FreeRTOS on SysTick, PendSV and SVC. Hard-float FPU. |
| Not used | | ADC peripheral, hardware SPI, RNG, WWDG and the other UARTs: none found by search. |

## 3. The options

### 3.1 What each one models

"Stock" means what Renode 1.17.1 ships (`platforms/cpus/stm32f4.repl` and its C# models, read at the source commit of
that release). QEMU: its documentation for the development version 11.1.93, fetched 2026-12-08.

| Part | A: Renode 1.17.1, stock | A: after the fixes in section 5 | B: host build | C: QEMU (STM32F405 boards) |
|---|---|---|---|---|
| CPU, Cortex-M4F with FPU | yes (`cortex-m4f`) | yes | no, runs as PC code | yes |
| Bootloader and A/B slots | runs the real images | yes | no | no flash model |
| RCC clocks | registers only. Does not follow `SW`/PLL changes (G4). | follows them | n/a | reset and enable only |
| Reset cause in `RCC_CSR` | always reads power-on (G2) | right cause | n/a | no |
| Backup registers | yes, kept over a reset | yes | n/a | no RTC |
| Flash erase and write | erase works, but with a wrong sector table, no busy time, no errors (G1) | right table, busy time, error injection | n/a | no flash interface |
| CRC unit | yes (matched the image CRC in the trial) | yes | n/a | no |
| IWDG | yes, 32 kHz, resets the machine | sets the reset flag | n/a | no |
| GPIO | yes, but pull-ups are not applied (G6) | plus models | n/a | no |
| EXTI | yes | yes | n/a | yes |
| TIM3, SysTick | yes, at a fixed clock | follows the RCC | n/a | timers yes |
| DWT cycle counter | model exists, not in `stm32f4.repl` (G5) | added | n/a | no |
| USART2 | yes (DMA request wired in the platform file) | yes | a PTY or socket | yes |
| DMA circular mode | no (G3) | yes | n/a | no DMA |
| I2C1 | yes (warns about the 48 MHz clock setting, works) | yes | n/a | no I2C |
| USB CDC | no: placeholder registers only (G7) | log by CPU hook or over J1 | stdout | no |
| MAX31855, ADS1015, HX711, zero-cross, boiler, pump | none | models (two done) | models | none |

Renode facts: VERIFIED (release v1.17.1 of 2026-11-23, Windows portable zip, sha256 `226e7f98…f8d9c` as listed by GitHub;
model sources at renode-infrastructure commit `137582ff`). QEMU facts: VERIFIED (qemu.org `system/arm/stm32.html`: F405
boards `netduinoplus2` and `olimex-stm32-h405`; "missing devices" lists GPIO, flash interface, I2C, RTC, DMA, CRC, USB OTG
and IWDG/WWDG; no STM32F411). The xPack fork of QEMU does not publish a board or device list on its landing page.
UNVERIFIED whether it models more.

### 3.2 What each would need

**A, Renode.** A platform file for the F411 (done: `renode/blackpill_f411ce.repl`). Replacement models for G1 to G4. A
plant model: a zero-cross source, observers on the four outputs, a boiler and a pressure model feeding the two sensor
models. Scenario tests in Robot Framework, through the runner Renode ships (`renode-test`; its
Python requirements on this PC are UNVERIFIED). Models are C#, compiled when the script
loads them (`include @file.cs`, VERIFIED in the trial), or Python for simple bus-mapped ones. No change to Renode itself.

**B, host build.** A new native env built like `display-sim`: the controller sources from `lib/GaggiMateController/` and
`ports/stm32/stm32_compat`, FreeRTOS's POSIX port, and a host Arduino layer (`millis`, `digitalWrite`, `Serial2` on a
PTY, `Wire`, `attachInterrupt`) with the same plant models in C++. About as much work as A's stage 4, and it runs code that
is not the shipped image. It cannot cover the bootloader, flash, slots, the watchdog reset, the post-mortem or an update.
It could be added later as a fast unit-level sim, but A covers more for the same effort.

**C, QEMU.** It would need an F411 machine and models for GPIO, flash, I2C, IWDG, RTC, DMA, CRC and USB, written in C
inside a QEMU fork, which is more work than all of A. Ruled out.

### 3.3 How time works (option A)

- Renode keeps a virtual clock. It advances with the instructions run (`PerformanceInMips 96`) and with model timers. The
  same inputs give the same run: runs 5 and 7 logged the first thermocouple frame at the same nanosecond. VERIFIED
  (trial).
- Speed on the owner's PC: 60 s of virtual time in 63 s of wall time, 40 s in 48 s, 35 s in 46 s, Renode's start-up
  included (longer when it compiles the models). VERIFIED (trial).
- The 20 s link-loss stop fired 21.0 s after "Initialization done" (6.373 s to 27.374 s). The check counts whole seconds
  (`(now - lastPingTime) / 1000 > 20`). VERIFIED (trial); DERIVED (why 21 s).
- Zero-cross at 50 Hz mains is 100 edges a second. A Renode timer in a C# model makes them. Cheap. DERIVED.
- IWDG: Renode uses 32 kHz. The real LSI runs anywhere from 17 to 47 kHz (STM32-PORT.md 13.1), so the sim shows the
  typical timeout only. VERIFIED (repl, datasheet).
- **Coupling with `display-sim`**, which runs on the wall clock: if Renode runs slower than real time, the module sees
  the controller as slow. The module's tightest timeout in an update is 1.5 s per chunk (`UartOtaSender.h`), and the
  controller's ping timeout is 20 s, so a speed of 0.75 times real time leaves room. DERIVED. Whether Renode can be held to
  real time when it would run faster is UNVERIFIED. So far it has always run below real time.

### 3.4 J1 to `display-sim` in WSL2

- Renode connects a UART to a TCP server socket (`emulation CreateServerSocketTerminal`), VERIFIED (trial), or on Linux to
  a pseudo-terminal, a PTY: a virtual serial port that a program opens like `/dev/ttyUSB0`
  (`emulation CreateUartPtyTerminal`). The PTY is UNVERIFIED here.
- **Recommended: run Renode inside WSL2 next to `display-sim`.** Use the Linux portable tarball
  (`renode-1.17.1.linux-portable.tar.gz`, 72.8 MB, .NET bundled, unpacked in the home folder, no `apt`). J1 then goes over
  `localhost` TCP or a PTY, with no firewall in between. UNVERIFIED that the tarball runs on the owner's Ubuntu without extra
  packages. The trial could not check it: WSL was busy with the stage 1 setup, and `wsl -e uname -a` timed out after 30 s.
- Fallback: Renode on Windows, as in this trial, with `display-sim` in WSL2 connecting to the Windows socket. That needs
  WSL's mirrored networking mode, or the Windows host address plus a firewall rule. UNVERIFIED on this PC.
- `display-sim` today replaces the whole controller client with a mock (`sim/comms/`), so it has no J1 transport. Stage 5
  adds an env that builds the real `GaggiMateClient` and `UartTransport` on a host serial port (a TCP client or a PTY),
  behind `GAGGIMATE_SIM` and a new `GM_SIM_J1` flag. For the update test it also needs `GM_CONTROLLER_SLOTS` with the two
  slot images embedded. `scripts/embed_controller_images_pre.py` targets the ESP32 build, so it needs a host variant, as
  `sim/web/web_ui_blob_sim.S` is for the web UI. And it needs `GM_REMOTE_LOG` for the controller log. VERIFIED (code:
  `platformio.ini`, `src/display/core/ControllerSlots.h`); DERIVED (what stage 5 adds).

## 4. Trial log (2026-12-08)

Set-up: Renode 1.17.1 Windows portable, unpacked under `%LOCALAPPDATA%\renode-sq06\renode`. It is a user-level folder
with no installer, and nothing outside it was changed. Images: `stm32-bootloader` (8,100 B in the 16 KB sector, built in
20 s) and `controller-stm32-blackpill-a` (slot.bin: image 161,268 B of 245,248 B, version `v0.0.0-g2974332`, confirmed,
built in 28 s). The run folders (`%LOCALAPPDATA%\renode-sq06\runs\`) stay outside the repo. Each run is
`docs/fork/side-quests/SQ-07/renode/run_trial.sh <virtual seconds>`.

| Run | Virtual / wall | What happened | Change after it |
|---|---|---|---|
| 1 | n/a | Renode stopped at the first comment: `.resc` comments are `#`, not `//`. It then waited on its monitor port. | `#` comments, a wall-time cap, `-P -1` |
| 2 | 5 s / 8 s | Bootloader `Reset_Handler` at 0, slot A `Reset_Handler` at 2.2 ms. The board check at 5 s read thermocouple frames `0x00000000`. `millis()` ran 4 % fast. | Clocks set to 96 MHz: the variant runs at 96 MHz, not 100 |
| 3 | stopped at 5.26 s | Stalled: 22,000 reads of `0xE0001004` (DWT cycle counter, unmapped) from `delayMicroseconds()`. | DWT model added to the platform (G5) |
| 4 | 60 s / 63 s | Board check fails 3 times, "Restarting...", SYSRESETREQ. Renode resets, the bootloader runs from the flash it kept and starts slot A again. 4 cycles of 12.5 s. | Sensor models written |
| 5 | 40 s / 48 s | With the MAX31855 and ADS1015 models: hardware verified, link opened, "Initialization done". The ADC runs at 500 samples/s with 0 errors. Ping timeout at 27.4 s. Brew and steam switches read as on. | PC14/PC15 driven to released (G6) |
| 6 | 30 s / 38 s | J1 on TCP port 3456. A probe on Windows got 2,055 bytes, 411 frames of `01 03 f0 e1`. These are the controller's keepalives while it looks for the module (`KEEPALIVE_SEARCH_INTERVAL_MS = 50` plus the loop period). | none |
| 7 | 35 s / 46 s | Final run, below. | |

Run 7, the controller log. The first column is virtual time. The lines starting with `==` come from CPU hooks at
`Reset_Handler`. The others are every `gm_log` line, caught at `gm_remote_log_append()`.

```text
[00:00:00.000000000] == bootloader Reset_Handler (a reset)
[00:00:00.002317875] == slot A Reset_Handler (the bootloader started the application)
[00:00:05.024740375] [5022][I][BoardCheck] MAX31855 frame 0: 0x01901900
[00:00:05.144720125] [5142][I][BoardCheck] MAX31855 frame 1: 0x01901900
[00:00:05.264718875] [5262][I][BoardCheck] MAX31855 frame 2: 0x01901900
[00:00:05.264789000] [5262][I][BoardCheck] MAX31855 answers, cold junction 25.0 C
[00:00:05.273256875] [5270][I][BoardCheck] ADC conversion at the slowest rate took 7985 us: ADS1015 (this build drives an ADS1015)
[00:00:05.273301750] [5270][I][GaggiMateController] Using Board: Gaggiuino PCB v3 (STM32F411 BlackPill) (hardware verified)
[00:00:05.273557500] [5270][I][HardwareScale] HX711 modules are ready after 0 ms
[00:00:05.274035375] [5271][W][HardwareScale] No HX711 detected (DOUT released 0/5, non-zero data 0); hardware scale disabled
[00:00:05.274660375] [5271][I][GaggiMateServer] Display link on UART rx=195 tx=194 @ 460800 baud
[00:00:06.374662500] [6372][I][DimmedPump] Detected ZC frequency: 0Hz
[00:00:06.375238750] [6372][I][Heater] Thermal feedforward setup - incoming water temp: 23.0°C, valve tracking: enabled
[00:00:06.375286125] [6372][I][Heater] Feedforward will be DISABLED based on Kff value (currently 0.000)
[00:00:06.375328000] [6372][I][Heater] Combined feedforward gain (Kff) set to: 0.000 output units per watt
[00:00:06.375473500] [6372][I][DigitalInput] Volatile state changed: 0, counter: 1
[00:00:06.375526500] [6372][I][DigitalInput] Stable State changed: 0, counter: 1
[00:00:06.375565125] [6372][I][DigitalInput] Volatile state changed: 0, counter: 1
[00:00:06.375618750] [6372][I][DigitalInput] Stable State changed: 0, counter: 1
[00:00:06.375628875] [6372][I][GaggiMateController] Initialization done
[00:00:06.625800125] [6623][I][slots] slot A: image v0.0.0-g2974332, seq 1, confirmed, 0 boots on trial (0 failed), bootloader v2
[00:00:15.375079625] [15372][I][ADSAdc] SPS ch0=500.0 ch1=0.0 ch2=0.0 ch3=0.0 errors=0 missed=0
[00:00:25.376481750] [25373][I][ADSAdc] SPS ch0=500.0 ch1=0.0 ch2=0.0 ch3=0.0 errors=0 missed=0
[00:00:27.375509375] [27373][E][GaggiMateController] Ping timeout detected. Turning off heater and pump for safety.
```

What this shows (VERIFIED by the trial unless marked):

- The bootloader's checks pass in Renode: the slot header, the vector table and the image CRC from Renode's CRC unit model.
  Otherwise it would not have started slot A (`boot_main.cpp`, `slotValid()`).
- FreeRTOS, the task watchdog and the IWDG run. No watchdog reset happened in 35 s, so the supervisor reloads the IWDG.
- USB start-up passes on Renode's placeholder registers, and the controller runs without a USB host.
- A reset keeps flash, as on the chip: four restarts in run 4, each starting slot A from the flash written once.
- "Detected ZC frequency: 0Hz" matches the machine's own boot (LEDGER L-172), because nothing makes zero-cross edges yet.
- The remaining Renode warnings in run 7 (305 lines) are I2C bits that the model leaves out (`ACK`, the 48 MHz `FREQ`,
  `CCR`, `TRISE`), USB placeholder registers, `RMVF`, and the flash cache bits. None stopped the firmware.

Where the trial stopped: at the time box, with nothing blocking. The next step, an update over J1, needs the module side
of the protocol. Neither `display-sim` nor `scripts/bench/` has it on a PC today (section 3.4), and it needs G1 to G4 fixed
first.

## 5. Gaps in Renode's stock models

| ID | Gap | What it breaks | Fix | Cost |
|---|---|---|---|---|
| G1 | Flash sector table: sector 4 is 16 KB at 0x10000 (the chip: 64 KB) and sector 5 is 64 KB at 0x20000 (the chip: 128 KB). Erase is instant: `BSY` is never set. Writes land whether or not `PG` is set or flash is locked. They overwrite instead of only clearing bits, and no error flag is ever set. VERIFIED (`STM32F4_FlashController.cs`). | Erasing slot A leaves 0x14000–0x1FFFF and 0x30000–0x3FFFF unerased. Writing over unerased flash "works" in the sim and fails on the chip, so an update test could pass where the machine fails. No erase time, no failed write. | Own flash controller model: a copy of the 279-line model with the F411 table, `BSY` for the datasheet's typical erase time in virtual time, `PG`/lock checks, a check that each programmed word was erased first (approach UNVERIFIED: a bus write hook on the flash range, or a shadow copy compared at each erase), and error injection from the monitor. | 1 day |
| G2 | `RCC_CSR` reset flags are fixed: they always read `0x0E000000` (power-on, pin, brown-out), and `RMVF` is ignored. VERIFIED (`STM32F4_RCC.cs`; `RMVF` warning in the trial). | A watchdog reset never shows as one, so the bootloader never counts a failed trial and never reverts (D6, `decide()`). The post-mortem's reset cause is always "power-on". | Own RCC model with real flags. The IWDG model sets `IWDGRSTF` before it resets. NVIC's `SystemResetRequest` output (VERIFIED in `NVIC.cs`) goes to the RCC model, which sets `SFTRSTF` and resets. | 0.5–1 day |
| G3 | DMA circular mode is not modelled (`CIRC` is a placeholder). VERIFIED (`STM32DMA.cs`). | The bootloader receives J1 by DMA into a 4 KB ring. After 4,096 bytes the stream stops, so an update (about 160 KB) cannot finish. | Own DMA model: reload `NDTR` and wrap the address when `CIRC` is set (about 30 lines). Worth offering upstream to Renode. | 0.5 day |
| G4 | SysTick runs at one fixed frequency and does not follow clock switches. The same holds for the timers and the UART baud rate. VERIFIED (`NVIC.cs`, `stm32f4.repl`). | The trial set 96 MHz for the application. The bootloader's update mode runs at 25 MHz, so its millisecond count runs 3.84 times fast: it gives up after about 7.8 s instead of 30 s, and leaves after 26 ms instead of 100 ms. DERIVED. | In G2's RCC model: work out SYSCLK from `CFGR`/`PLLCFGR` on each change and set the NVIC's SysTick and the DWT frequency. | 0.5 day |
| G5 | No DWT cycle counter in `stm32f4.repl`. VERIFIED (trial run 3). | `delayMicroseconds()` never returns. | Done: one entry in `blackpill_f411ce.repl`. | done |
| G6 | GPIO pull-ups are stored but not applied, so an open input reads low. VERIFIED (`STM32_GPIOPort.cs`; trial run 5). | The brew and steam switches read as on. | Done for PC14/PC15 in the reset macro. A plant model drives any other inputs. | done |
| G7 | USB OTG FS has placeholder registers only. VERIFIED (`stm32f4.repl`). Renode has a DesignWare USB OTG device model, but it would need USB/IP to reach the PC. | No CDC log or console on USB. | The log comes from a CPU hook (done). The console goes over J1 with `GM_REMOTE_LOG` once stage 5's transport exists. USB/IP is not recommended. | done / stage 5 |
| G8 | An erase does not stall the CPU's reads from flash. DERIVED (memory model). | A bug that runs code from flash during an erase would not show. The bootloader runs from SRAM for this reason (13.6). | None cheap. It stays a check on the machine (T-32's bench). | limit |
| G9 | Instruction-count timing: no flash wait states, no bus contention. DERIVED. | Microsecond-level timing is not faithful (the 460800-baud margins, ISR latency). | None. The sim answers "does the logic do the right thing", not "is it fast enough". | limit |

None of these needs a change to the firmware.

## 6. Firmware hooks

None needed so far. The trial ran the exact `slot.bin` that the module would carry. The log came from a CPU hook at
`gm_remote_log_append()`: Renode runs a few lines of Python each time the CPU reaches that address, with no code change.
This is the strongest point of option A: the sim tests the shipped bytes.

If a later stage needs a hook (for example a deterministic fault), use the existing test flag (`GM_STM32_TEST_FAULT`, T-15)
in a separate build. A new flag would be `GM_SIM_*`, kept beside the safety code, never inside it. Proposal only. None is
planned.

## 7. Is stage 5 reachable, and at what cost

Yes. The estimates are agent working days, one session per item, with no owner time at the machine. The owner's time is
review only.

| Item | Work | Days |
|---|---|---|
| 4a | Renode in WSL2 (Linux portable tarball in the home folder); one command that builds the images and starts the sim; Windows fallback kept | 0.5 |
| 4b | G1 to G4 as models compiled at load time, with a small Robot test each; offer G1 and G3 upstream | 2–3 |
| 4c | Plant: 100 Hz zero-cross source, observers on heater/SSR2/pump/valve, first-order boiler model into the MAX31855 model, pressure model into the ADS1015 model; HX711 optional | 1.5–2 |
| 4d | Safety scenarios as Robot tests: link loss (already trips), thermal runaway, the fail-safe on a fault and the task-watchdog stall (both with a `GM_STM32_TEST_FAULT` build), watchdog reset and post-mortem report | 1–1.5 |
| **Stage 4** | | **5–7** |
| 5a | `display-sim` env with the real J1 client on a host serial port (TCP or PTY), behind `GAGGIMATE_SIM` and `GM_SIM_J1` | 1.5–2 |
| 5b | `GM_CONTROLLER_SLOTS` with the two slot images embedded on the host, and `GM_REMOTE_LOG` | 1 |
| 5c | Scenarios: brew; link drop (close the socket); controller log over the sim's web server; update; update cut off part-way (drop the socket mid-transfer, reset during an erase by a hook on `FLASH_CR.STRT`, corrupt a chunk); revert after three failed trials (a slot B image that stalls) | 2–3 |
| 5d | One command for the whole machine, docs in HANDOVER.md | 0.5 |
| **Stage 5** | | **5–7** |

Risks: the two clocks (Renode's virtual clock, the display sim's wall clock) drifting under load (section 3.3); the sim's
models being plausible rather than calibrated; Renode's own changes (pin 1.17.1 and update on purpose); upstream
`display-sim` changes conflicting with the J1 env (keep it in new files).

## 8. Proposed replacement text for stages 4 and 5

To paste into `SQ-07-simulate-the-machine.md` by the session that owns it, if the owner agrees.

> ### Stage 4: BlackPill sim in Renode
>
> - **Needs:** stage 3's go (`SQ-07/stage-3-feasibility.md`). No machine.
> - **Do:**
>   - Move the stage 3 trial files from `docs/fork/side-quests/SQ-07/renode/` to a new top-level `sim-stm32/` folder (not `sim/`,
>     which is upstream's, and not under `ports/stm32/`, which PlatformIO scans for libraries). Run Renode 1.17.1 from the
>     Linux portable tarball in WSL2's home folder (no `apt`), with the Windows portable zip as a fallback. One command
>     builds both images and starts the sim.
>   - Replace four stock models (stage 3, gaps G1 to G4): the flash controller (F411 sector table, erase time, `PG` and
>     lock checks, AND-only writes, error injection), the RCC (reset-cause flags, and SysTick following the clock), the IWDG
>     (sets `IWDGRSTF`) and the DMA (circular mode). Offer the flash and DMA fixes to Renode upstream.
>   - Add the plant: a 100 Hz zero-cross source on PA0, observers on the four outputs, a first-order boiler that feeds the
>     MAX31855 model, a pressure model that feeds the ADS1015 model. Plausible, not calibrated.
>   - Write Robot Framework tests (`renode-test`) for: boot to "Initialization done"; heat to the setpoint; the 20 s
>     link-loss stop; thermal runaway; the fail-safe on a fault and the task-watchdog stall (`GM_STM32_TEST_FAULT` builds);
>     the post-mortem report after the watchdog reset.
> - **Done when:** one command boots the real bootloader and slot image, the simulated boiler reaches the setpoint, each
>   safety path trips in a Robot test, and HANDOVER.md says how to run it. No firmware change.
>
> ### Stage 5: The whole machine
>
> - **Needs:** stages 1 and 4.
> - **Do:**
>   - Add a `display-sim` env (new files, flag `GM_SIM_J1` beside `GAGGIMATE_SIM`) that builds the real J1 client and
>     transport on a host serial port: a TCP client or a PTY to Renode's USART2. Add `GM_REMOTE_LOG` and
>     `GM_CONTROLLER_SLOTS`, with the slot A and B images embedded for the host.
>   - Run: a brew; a link drop; the controller log and console over the sim's web server; a controller update through the
>     module (SQ-02); an update cut off part-way (socket closed mid-transfer, a reset during an erase, a corrupt chunk); and
>     a revert after three failed trials of a slot image that stalls.
> - **Done when:** each of those runs on the PC from one command, as Robot tests where possible, and AGENTS.md says which
>   claims a sim run supports ("sim-tested", not "verified on the machine"). Limits that stay with the machine: microsecond
>   timing, flash read stalls during an erase, electrical faults and mains.

## 9. Files here

| File | What it is |
|---|---|
| `renode/blackpill_f411ce.repl` | The BlackPill for Renode: Renode's STM32F4 description with the F411's FPU, 512 KB flash, 128 KB SRAM, 96 MHz clocks, USART2 DMA request, DWT. |
| `renode/gaggiuino_v3_sensors.repl` | The MAX31855 and ADS1015 models wired to their pins and bus. |
| `renode/models/GaggiMax31855.cs`, `renode/models/GaggiAds1015.cs` | The two sensor models (C#, compiled by Renode at load time). Temperatures and voltages are properties, settable from the monitor. |
| `renode/gaggimate_blackpill.resc` | Machine set-up: load both images once, reset macro, switches released. |
| `renode/run_trial.sh` | Headless run for N virtual seconds (Git Bash). Writes the controller log and Renode's log to a run folder outside the repo. `J1_PORT=3456` puts J1 on a TCP socket. |
| `renode/j1_probe.py` | Connects to that socket and counts the frames that arrive. |

## 10. Found on the way (out of scope)

- `ports/stm32/stm32_compat/src/esp_timer.cpp:49` says TIM3 runs at 100 MHz. With STM32duino's BlackPill variant it runs at
  96 MHz. The code reads the clock at run time, so only the comment's "about 42 s" is off (it is about 44.7 s). VERIFIED
  (variant source). Worth a one-line fix in a later card.
