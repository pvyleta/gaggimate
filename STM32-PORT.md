# STM32-PORT: the GaggiMate controller on the BlackPill itself

The controller half of the drop-in swap (LEDGER D-11, HANDOVER.md): GaggiMate's controller firmware built for the
STM32F411 BlackPill that already sits in the Gaggiuino PCB v3 socket, so the board, the BlackPill and the cables stay as
they are. Branch `stm32-blackpill-spike` (the name is from when this was a spike), env `controller-stm32-blackpill`.
Written 2026-12-05, updated 2026-12-06. **It compiles and links. Nothing has run on hardware**, not even in an emulator,
so every statement about run-time behaviour below is DERIVED from reading source, never BENCH.

Changes on 2026-12-06: the ESP32 adapter config (`GAGGIUINO_V3_ESP`) and its two envs were removed from this branch
(SHELVED.md), so `-DGAGGIUINO_V3` now means this build only and stops with an `#error` without `-DGM_PLATFORM_STM32`;
the env uploads over DFU (`upload_protocol = dfu`); comments say "port" instead of "spike". Rebuilt the same day: flash
and RAM identical to the figures below, stock `controller` still 735,153 B.

Later on 2026-12-06 (T-04): every fault path now drives heater, SSR2, pump and valve off before it stops (section 7,
finding 3), and FreeRTOS checks task stacks and reports failed allocations. Flash 153,404 B (-456 B), RAM 23,172 B
(+8 B); stock `controller` still 735,153 B. Not run on hardware either.

## 1. Result

The controller firmware builds for the STM32F411 BlackPill with 107 added lines in 10 existing files, one new env, one
build script and a 12-file shim library of about 500 lines; the fault-path fail-safe (T-04) added one source file, a pin
header beside the config and three small headers in the shim, and the task watchdog (T-05) one source file, two shim
headers and a guarded mark in four task loops. Flash use is 153,716 B of 524,288 B (29.3%), static RAM 23,196 B of
131,072 B (17.7%). The stock ESP32 `controller` env is byte-identical to the baseline afterwards
(735,153 B), so the edits do not touch the existing targets. An independent code review of the shim found ten
run-time problems that compile cleanly; section 7 lists them and which are fixed.

What the build shows: fit (flash and RAM have large headroom) and porting surface (small, mostly API shims). What it does
not show: that any of it works. The hard part of this port is behaviour on the real chip (timing, interrupts, the
RTOS, the UART link), and that is the part nobody has run. See section 6.

## 2. Measurements (VERIFIED: PlatformIO build output and the linker map)

| Item | STM32 port | Stock ESP32-S3 `controller` |
|---|---|---|
| Flash | 153,716 B of 524,288 B (29.3%) | 735,153 B of 3,342,336 B |
| Static RAM (.data + .bss) | 23,196 B of 131,072 B (17.7%) | 61,812 B of 327,680 B |
| Toolchain | GCC 12.3.1 (arm-none-eabi) | GCC 8.4 (xtensa) |

Flash by owner, from the linker map (approximate, grouped by archive):

| Owner | STM32 | ESP32 (same grouping method) |
|---|---|---|
| GaggiMateController (controller logic) | 43.3 KB | 53.5 KB |
| NanoPbComm (protocol and UART link) | 12.0 KB | 25.6 KB (includes BLE) |
| NayrodPID | 7.8 KB | 8.9 KB |
| nanopb runtime and generated code | 7.9 KB | 8.6 KB |
| Everything else (libc, FreeRTOS, HAL, USB CDC, I2C, drivers) | about 80 KB | about 530 KB |

GaggiMate's own code is about 74 KB on the STM32. The rest is platform. Of that, 10 KB is newlib's float `printf`, linked
only so the log can print floats (`-Wl,-u,_printf_float`); drop it if the log does not need them. The first build, before
the review fixes, was 142,684 B and 18,940 B; the extra RAM is the UART buffers (4 KB receive, 1 KB transmit). Before
the fail-safe (T-04) it was 153,860 B and 23,164 B: about 70 inline assert loops became 6-byte calls. Before the task
watchdog (T-05) it was 153,404 B and 23,172 B.

**RAM left for stacks and heap.** The linker script gives the FreeRTOS heap everything after `.bss` except 1 KB of main
stack and 512 B reserved heap: about 106 KB. Task stacks keep the ESP byte sizes (the shim converts to words), which for
this config is about 44 KB in the worst case (loop 8 KB, six 3 KB control tasks, link pump 4 KB, UART OTA 6 KB,
`esp_timer` 1 KB, task watchdog supervisor 768 B, HX711 4.6 KB if a scale is fitted, idle and timer tasks 1.5 KB). That leaves roughly 60 KB for
queues, TCBs and every `new`. DERIVED; the real high-water marks are unmeasured and the stacks are very likely too big.

**Dead weight that can go:** the UART OTA receiver still builds and starts, with its 6 KB task stack, queue and a 1 KB static
request buffer, although every update is refused (`Update.h` shim). About 9 KB of RAM.

## 3. What it took

New files:

| File | Purpose |
|---|---|
| `ports/stm32/stm32_compat/src/esp_compat.h` | The shim, force-included into the project's own C++ sources: `ESP_LOGx`, `xTaskCreate` with ESP byte stack depths converted to words, `xTaskCreatePinnedToCore`, `portMUX_TYPE` and `portENTER_CRITICAL(&mux)` onto `vPortEnterCritical`, `std::mutex` on a FreeRTOS mutex, an `int`-mode `attachInterrupt`, a `Wire1.begin(sda, scl, clock)` shim, `ESP.restart()`, `heap_caps_*` |
| `.../esp_timer.h`, `esp_timer.cpp` | `esp_timer_get_time()` as a 64-bit clock and one-shot timers on a `HardwareTimer` (TIM3) plus a service task. Used by `ADSAdc` |
| `.../esp_compat.cpp` | `gm_log`, `ESP`, `gm_Wire1`, and a `yield()` that sleeps one tick so `delay()` stops spinning |
| `.../Preferences.h` | RAM-only stand-in. Nothing persists |
| `.../Update.h` | OTA stand-in that refuses every update |
| `.../NoBleServerTransport.h` | A transport that is never up, in place of NimBLE |
| `.../ExtensionIOXL9555.hpp` | The XL9555 address constants only, so `SensorLib` is not built |
| `.../gm_failsafe.h` | Declares `gm_failsafe_stop()` and the `GM_FAULT_*` reason codes, in C, for the two headers below |
| `.../hal_conf_extra.h` | Read by the core's HAL config: turns `Error_Handler()` and `_Error_Handler()` into calls to the fail-safe stop |
| `.../STM32FreeRTOSConfig.h` | Read by STM32duino FreeRTOS in place of its default config: the defaults, plus `configASSERT` into the stop, stack-overflow check 2 and the malloc-failed hook |
| `src/controller/stm32_failsafe.cpp` | The fail-safe stop (interrupts masked, the four outputs driven off through GPIO registers, spin without watchdog reloads) and the handlers that end in it: NMI, HardFault, MemManage, BusFault, UsageFault, the two FreeRTOS hooks, `_exit()` |
| `.../gm_task_watchdog.h` | The task watchdog's interface: the mark slots and `gm_task_alive()`, which the control tasks call once per pass (a tick read and one 32-bit store) |
| `.../gm_task_watchdog_logic.h` | The task watchdog's rules and timeouts, pure, with host tests in `test/test_task_watchdog` |
| `src/controller/stm32_task_watchdog.cpp` | The supervisor task (top priority, every 100 ms): reloads `IWatchdog` only while every mark is fresh, else calls the fail-safe stop |
| `lib/GaggiMateController/src/GaggiuinoV3Outputs.h` | Heater, SSR2, pump and valve pins and on levels as compile-time constants: the one list both the config and the fail-safe use |
| `scripts/stm32_sources.py` | Skips the BLE, display-client and UART-OTA-sender translation units, force-includes the shim into project code only, and renames the FreeRTOS library's own three fault handlers so the fail-safe's are linked |
| `[env:controller-stm32-blackpill]` | 63 lines of `platformio.ini` |

Edits to existing files (all behind `GM_PLATFORM_STM32` or `GM_NO_BLE`, or neutral):

| File | Change |
|---|---|
| `ControllerConfig.h` | `GAGGIUINO_V3_STM32`: the V3 pin map as STM32duino pin names (+41 lines, data); the four output pins come from `GaggiuinoV3Outputs.h` |
| `GaggiMateController.cpp` | Select that config, skip add-on probing, pass `Serial2` to `enableUart` |
| `GaggiMateServer.h/.cpp` | Stub BLE transport; STM32 serial setup (`Uart::setRx/setTx`, build-time buffer sizes); no `onReceive` |
| `PwmLight.h` | `analogWrite` in place of LEDC |
| `ADSAdc.h`, `HardwareScale.h`, `Max31855Thermocouple.h`, `NtcThermistor.h` | `[[noreturn]]` on the declaration of a task function that is defined `[[noreturn]]`. GCC 12 rejects it otherwise. Valid on the ESP toolchain too |
| `src/controller/main.cpp` | Drive the four output pins (`GAGGIUINO_V3_OUTPUTS`) off first, start the task watchdog (and `IWatchdog`), start FreeRTOS, run setup and loop inside a task that marks itself alive after each pass |
| `Heater.cpp`, `Max31855Thermocouple.cpp`, `ADSAdc.cpp`, `DimmedPump.cpp` | Under `GM_PLATFORM_STM32`: include `gm_task_watchdog.h` and call `gm_task_alive()` after each pass of the task loop (T-05) |

Only the `[[noreturn]]` edits and the `main.cpp` and `GaggiMateServer` hooks are more than one line each. The control
code (heater PID, pressure controller, pump, thermocouple, safety logic, protocol) is unchanged.

## 4. What went wrong on the way (each is a cost a real port pays)

1. **Toolchain.** The PlatformIO `ststm32` default is GCC 7.2, too old for the controller's C++17. It needs
   `platformio/toolchain-gccarmnoneeabi@~1.120301.0`.
2. **Core 3.x is ArduinoCore-API.** `attachInterrupt` takes a `PinStatus` enum, so the PSM library (pump dimming, a
   separate git dependency) did not compile with its `int` mode. `HardwareSerial` is the abstract base and the pin setters
   are on `Uart`. `Serial2` exists only with `-DENABLE_HWSERIAL2`. Pin names such as `PA15` are macros from the variant
   header, so `ControllerConfig.h` only compiles after `Arduino.h`.
3. **`std::mutex` does not exist** in arm-none-eabi libstdc++ (no gthreads). One use, in `HeaterCoordinator`.
4. **GCC 12 is stricter than the ESP toolchain** about `[[noreturn]]` on a first declaration.
5. **`delay()` busy-waits under FreeRTOS.** STM32duino's `delay()` loops on an empty weak `yield()`. The controller calls it
   (a 250 ms `delay` per loop pass), so without the `yield()` override one task would burn the CPU.
6. **The first build layout leaked.** With the shim in `lib/`, PlatformIO's library finder picked it up in every ESP32 env
   (its `freertos/*.h` shadow ESP-IDF's) and broke them. The regression rebuild caught it; the shim now lives under
   `ports/stm32/` and only the STM32 env adds it with `lib_extra_dirs` and `lib_deps`.
7. **Kernel critical sections before the scheduler starts** leave interrupts masked on Cortex-M, so setup must run inside a
   task, which is why `main.cpp` differs.

## 5. Stubbed or not ported

| Feature | State |
|---|---|
| BLE link | Not present. The display must be wired to J1 (USART2, PA2/PA3) |
| Controller OTA | Refused. Flash over USB DFU or ST-Link. The receiver code still builds and wastes about 9 KB RAM |
| Persistent settings (`Preferences`) | RAM only. The controller stores one blob, and only for dual-boiler machines, so a V3 never writes it |
| Add-on port, gear pump, LED controller, ToF | Probing compiled out. The drivers still link (SoftWire, overrides) and are unused |
| HX711 scale | Compiles. Its read loop (critical section, 24 clocks) is unreviewed on this core. Out of scope: the owner has no scale, and boot detection disables it (LEDGER L-140). Keep its pins: pin 0 is PA0 here |
| Status LEDs | `analogWrite`; the V3 config has no LED pins |
| Watchdog | Task watchdog (T-05, LEDGER L-147). Loop, heater, thermocouple, ADC and pump tasks mark themselves alive after each pass; a supervisor at the top priority checks the marks every 100 ms on the crystal-driven tick and reloads `IWatchdog` only while all are fresh. Timeouts: loop 2 s, heater 2 s, thermocouple 1 s, ADC 2 s, pump 1 s. Start-up (`setup()` until the loop's first mark) gets 15 s; after it, a task that has not marked yet gets its own timeout, so one that never starts is caught too. A stale mark calls the fail-safe stop at once (outputs off, `GM_FAULT_TASK_STALL`, task in `gm_stalled_task`), and `IWatchdog` (2 s nominal, 1.4 to 3.8 s over the LSI clock's 17 to 47 kHz, started in `setup()`) then resets the chip. Not run on the chip |
| Logging | USB CDC, dropped when no terminal is open. USART2 is the display link |

## 6. Run-time risks still open

- **ADC timing.** `ADSAdc` schedules conversions with `esp_timer` one-shots of about 100 µs to 1.4 ms. The shim runs them on a
  16-bit `HardwareTimer` and wakes a task, then does blocking I2C. At 500 SPS that is my estimate of 15 to 20% of the
  single core in I2C waits (not measured). Pressure control depends on it.
- **Ambiguous overload, resolved the intended way.** The build warns that `Wire1.begin(_sda_pin, _scl_pin,
  ADC_I2C_CLOCK_HZ)` in `ADSAdc.cpp:17` is ambiguous under ISO C++. GCC picks candidate 1, the shim's
  `GmTwoWire::begin(int, int, uint32_t)`, which is the one meant. A cast or an exact-type overload in the shim would
  silence it. (Seen in the build log of 2026-12-06; pre-existing.)
- **Main stack is 1 KB** (`_Min_Stack_Size = 0x400` in the variant linker script) and serves every interrupt, including
  the USB CDC stack's, with FPU frames. The newlib heap grows right up to it. Unmeasured.
- **Stack sizes are copies of ESP32 figures.** Cortex-M frames are smaller, but `printf`-style logging and `std::function`
  chains may not be. Measure with `uxTaskGetStackHighWaterMark` before trusting or trimming.
- **Zero-cross and pump drive.** PSM is plain Arduino API and ran on this chip in Gaggiuino, but not through this core,
  this RTOS or these interrupt priorities. Its interrupt can be held off by a kernel critical section.
- **Several tasks write the USB CDC port**, which the core assumes has one writer.
- **The PCB's driver stages** for PA15 (heater), PA1 (pump) and PC13 (valve) are unchecked, so whether a floating pin at
  reset switches anything is open. `setup()` now drives all four low first, which narrows the window to the bootloader and
  the first milliseconds. R-07 (no pull-down) applies unchanged.
- **Fault paths: one left.** Since T-04 every fault ends with the outputs off (section 7, finding 3), except an interrupt
  that the build enables without a handler: its vector still points at the startup file's `Default_Handler` loop, which
  leaves the outputs at their last level until the watchdog resets the chip (1.4 to 3.8 s over the LSI clock's range, from
  the supervisor's last reload; T-05).
  Covering it means naming every unused vector; nothing in this build is known to enable one.
- **A failed allocation now stops the controller** (malloc-failed hook), also where the caller would have coped with a null
  pointer. In this build a null from `new`, a FreeRTOS create call (the controller asserts on its queue) or the `Wire`
  buffers already ended in a stop or a spin, so no working path is known to be lost; the trade is deliberate.
- **A checked task that never starts now stops the controller** (T-05). The one known case: an ADC that does not answer at
  boot makes `ADSAdc::setup()` return before it creates its task, so about 2 s after start-up the supervisor stops the
  outputs and the chip resets, on every boot, where stock firmware would run on without pressure readings. A failing
  hardware check (about 13 s to its own restart) can be ended by the 15 s start-up budget instead, with the same reset.
  The trade is deliberate. The list of checked tasks fits the V3 config only; a config without a dimmed pump, an ADC or a
  MAX31855 would stop the same way.
- **The task timeouts rest on pass lengths read from the code, not measured** (LEDGER L-147). The longest is the heater's
  autotune pass (999 ms against a 2 s timeout). If a log line over a stalled USB terminal or a slow I2C bus stretches a
  pass past its timeout, the controller stops; T-06's logging should show the real figures.
- **The fail-safe cannot hold the outputs off through a reset.** After the watchdog resets the chip the pins float through
  the bootloader until `setup()` drives them again (R-07), and if the fault repeats the controller restarts in a loop with
  the outputs off most of the time. Nothing records why it stopped across the reset; `gm_fault_reason` (and, for a task
  stall, `gm_stalled_task`) is visible to a debugger only while it spins.

## 7. Independent review

An Opus subagent read the shim, the guarded edits and the STM32duino core and FreeRTOS sources, read-only, and was asked
for places that compile but behave wrongly or unsafely. I checked its headline claims against the source before acting.

| # | Finding | Status |
|---|---|---|
| 1 | The 64-bit clock treated the core's backward steps (about 1 ms, with SysTick masked) as a 71.6 minute wrap. Would give `DimmedPump` an `elapsed` of about 4295 s and wind up the pressure controller | Fixed: only a jump of under half the range that lands below the last value is a wrap. CONFIRMED by the reviewer from source, not run |
| 2 | Every timer re-arm fired the interrupt at once (update flag left set by `setOverflow`, `resume()` does not clear it), so the service task at priority 5 would spin and starve the control tasks | Fixed: clear the update flag before `resume()`. `resume()`'s own comment and code disagree, which I confirmed. The flag-set half is the reviewer's reading of the HAL, not checked |
| 3 | The core's fault handlers blink `LED_BUILTIN` (PC13, the valve SSR here); `configASSERT` masks interrupts and spins with the outputs at their last level; the watchdog started only after setup | Fixed (T-04, 2026-12-06), built, not run: every path ends in `gm_failsafe_stop()` (`src/controller/stm32_failsafe.cpp`), which masks interrupts, drives heater, SSR2, pump and valve to their off level through the GPIO registers (`BSRR`, then push-pull and output mode, port clock enabled first) from the constants in `GaggiuinoV3Outputs.h`, and spins without feeding the watchdog. Covered: HardFault, MemManage, BusFault, UsageFault and NMI (each restarts the main stack at its top first), the core's `Error_Handler()` and `_Error_Handler()` (macros, as the build defines `NDEBUG`), a failed `configASSERT`, the FreeRTOS stack-overflow hook (check 2, newly on) and malloc-failed hook (newly on), and `_exit()`, where `abort()` ends. The map and disassembly show the vector table pointing at these handlers, the FreeRTOS library's blinking ones discarded, and 69 call sites reaching the stop (LEDGER L-142, L-143). Earlier: `LED_BUILTIN` is PB1, the watchdog starts first (since T-05 in `setup()`, before the scheduler), outputs are off at start. Left open: unused interrupt vectors (section 6) |
| 4 | PA15 (heater) is JTDI with a pull-up after reset and is not configured until after the 5 s boot grace | Fixed in firmware (pins low first thing in `setup()`). Whether it ever reached the SSR depends on the PCB driver stage, which nobody has checked |
| 5 | `if (!Serial)` sleeps 10 ms per log call (`USBSerial::operator bool` calls `delay(10)`) | Fixed: `Serial.dtr()`. CONFIRMED |
| 6 | 1 KB receive buffer at 460800 baud is 22 ms, thinner than the 15 ms poll plus scheduling delay | Fixed: 4096 B receive, 1024 B transmit. Polling still 15 ms |
| 7 | A comment claimed the zero-cross interrupt is never masked; EXTI priority 6 is masked by BASEPRI | Comment fixed |
| 8 | `setOverflow` limit: the core multiplies in 32 bits, so the real limit is about 42 s, not 4000 s | Fixed: clamp to 40 s. CONFIRMED |
| 9 | newlib-nano prints nothing for `%f` | Fixed with `-Wl,-u,_printf_float` (+10 KB flash). The platform's own float flag was not found in the installed `ststm32`, so I used the linker flag |
| 10 | 1 KB interrupt stack; several tasks writing USB CDC | Open (section 6) |
| 11 | (Known before the review, section 5.) The watchdog was fed by the loop task only, so a dead heater, thermocouple, ADC or pump task went unnoticed while the loop ran | Fixed (T-05, 2026-12-06), built, not run: the five tasks mark themselves alive, a top-priority supervisor reloads `IWatchdog` only while every mark is fresh and calls the fail-safe stop on a stale one (section 5, LEDGER L-147). Host tests of the rules pass, with 8 mutations caught |

Checked and found fine by the reviewer: TIM3 is not used by tone (TIM10), Servo (TIM11) or `analogWrite` in this config; timer
interrupt priority 14 is legal for `vTaskNotifyGiveFromISR`; `pause()` inside the callback is safe; FreeRTOS calls from static
constructors (the `Endpoint` queue and mutex) only leave interrupts masked until the scheduler starts, and SysTick and USB are
not among the masked ones; stack depths are converted consistently; `yield()` is called only by `delay()` and an unused
ADS1X15 path; PSM's pin and edge arguments survive the shim; `IWatchdog.begin` takes microseconds; the build needs no libatomic
(the project builds with `-fno-exceptions` and `-fno-rtti`). Not verified by anyone: the PCB's driver stages and the real
interrupt stack depth.

What this says about the port as a whole: the compile-time porting work was the small part. Findings 1 and 2 would most likely
have disturbed pump and ADC timing in ways that look like tuning problems, and nothing in a successful build points at them.
Most of what remains is hardware time and review. Some code is still owed too: persistent settings if a dual-boiler config is
ever wanted, and removing the dead OTA receiver. (Forcing the outputs off in the fault paths was on this list until T-04, and
a watchdog that checks the control tasks until T-05.)

## 8. Reproduce

```powershell
python -m platformio run -e controller-stm32-blackpill
```

The first run downloads the `ststm32` platform, the GCC 12 toolchain, the STM32 core and the libraries (the first build took
about 15 minutes on this connection, almost all download). Run `python -m platformio run -e controller` afterwards and expect
735,153 B flash.

Flashing (not yet done on this machine): put the BlackPill in DFU mode (hold BOOT0, tap NRST, release BOOT0) and run

```powershell
python -m platformio run -e controller-stm32-blackpill -t upload
```

PlatformIO's DFU upload uses `dfu-util`, which on Windows usually needs the WinUSB driver on the "STM32 BOOTLOADER" device
(UNVERIFIED here). The alternative is the tool used for Gaggiuino updates: write
`.pio/build/controller-stm32-blackpill/firmware.bin` at `0x08000000` with STM32CubeProgrammer.

## 9. What would settle it

These are folded into PLAN phases 2, 4 and 5. In order of cost, none of which needs mains:

1. Flash the BlackPill in its socket with the machine unplugged from mains and read the boot log over USB CDC: hardware
   check, ADC detection, thermocouple.
2. Log task stack high-water marks and free heap, then size the stacks.
3. Scope the zero-cross input (PA0) and the pump drive output (PA1) with a signal generator standing in for the mains
   zero-cross, before connecting any load.
4. Bring up the UART link to the headless display env and check the 460800 baud receive path under load.
5. Run the task watchdog (T-05) through a boot and a long idle and brew with no stop, and check that killing one task
   (debugger) stops the outputs within its timeout.
