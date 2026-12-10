# STM32-PORT: the GaggiMate controller on the BlackPill itself

The controller half of the drop-in swap (LEDGER D-11, HANDOVER.md): GaggiMate's controller firmware built for the
STM32F411 BlackPill that already sits in the Gaggiuino PCB v3 socket, so the board, the BlackPill and the cables stay as
they are. Branch `master` (until 2026-12-07 `stm32-blackpill-spike`, named when this was a spike; LEDGER D-13), env `controller-stm32-blackpill`.
Written 2026-12-05, updated 2026-12-06. **It compiles and links. Nothing has run on hardware**, not even in an emulator,
so every statement about run-time behaviour below is DERIVED from reading source, never BENCH.

Changes on 2026-12-06: the ESP32 adapter config (`GAGGIUINO_V3_ESP`) and its two envs were removed from this branch
(issues labelled `shelved`), so `-DGAGGIUINO_V3` now means this build only and stops with an `#error` without `-DGM_PLATFORM_STM32`;
the env uploads over DFU (`upload_protocol = dfu`); comments say "port" instead of "spike". Rebuilt the same day: flash
and RAM identical to the figures below, stock `controller` still 735,153 B.

Later on 2026-12-06 (T-04): every fault path now drives heater, SSR2, pump and valve off before it stops (section 7,
finding 3), and FreeRTOS checks task stacks and reports failed allocations. Flash 153,404 B (-456 B), RAM 23,172 B
(+8 B); stock `controller` still 735,153 B. Not run on hardware either.

Later on 2026-12-06 (T-06): bring-up diagnostics behind `-DGM_STM32_DIAG`, which `env:controller-stm32-blackpill` sets for now
(section 10): a low-priority task logs stack margins, heap, the main stack, ADC timing and the task watchdog's mark gaps over
USB CDC every 10 s, without ever waiting for the host. Flash 156,140 B and RAM 23,532 B with it (153,716 B and 23,196 B without);
stock `controller` still 735,153 B and 61,812 B. Not run on hardware either.

Later on 2026-12-06 (T-17): `gm_log` and the diagnostics now share one write function that queues a line only if the whole line
fits the USB CDC transmit queue, so no task ever waits for the host (section 6, the `ldrop` field in section 10). The queue is
raised to 4 packets. Flash 155,628 B and RAM 23,668 B (153,228 B and 23,324 B without the diagnostics); stock `controller` still
735,153 B and 61,812 B. Not run on hardware either.

Later on 2026-12-06 (T-07): the UART OTA receiver is replaced by one that only refuses, with the same answers (section 2, 5);
the ambiguous `Wire1.begin` warning is gone (section 6); the USB manufacturer and product strings now reach the binary (section 6).
Flash 154,340 B and RAM 21,604 B (151,956 B and 21,260 B without the diagnostics), 8 KB less heap in use at start-up; stock
`controller` still 735,153 B and 61,812 B. Not run on hardware either.

Later on 2026-12-06 (T-15): the fail-safe stop, after the outputs are off, keeps why it stopped in the RTC backup registers, and a
low-priority task reports it with the reset cause each time a terminal opens the port (section 11); the 32 interrupt vectors that
nothing handled now end in the stop too (section 6). A build flag, off by default, makes a fault on purpose for T-12.
Flash 156,604 B and RAM 22,396 B; stock `controller` still 735,153 B and 61,812 B. Not run on hardware either.

Later on 2026-12-06 (T-18): the serial `S` status dump is held in a 2 KB backlog and sent over the next loop passes, a whole line
at a time as the USB queue has room, so a terminal that reads gets all of it and no task waits (section 6). Flash 157,012 B and
RAM 24,460 B; stock `controller` still 735,153 B and 61,812 B. Not run on hardware either.

Later on 2026-12-06 (T-19): the thermocouple filter starts from the first valid reading instead of from 0, so after a reset with
a hot boiler the heater sees the boiler's temperature at once instead of a cold one for about 3 s (section 3); and the display
link has a fallback to 115200 baud for T-13 (section 9, step 4). Both come from the other STM32 port of GaggiMate (LEDGER L-156).
Flash 157,028 B and RAM 24,460 B; stock `controller` still 735,153 B and 61,812 B, its code and data byte-identical (section 3).
The filter change is in the image flashed for T-13 (LEDGER L-157), which booted normally; a hot restart, the only case where it
differs from upstream, has not been seen. With the stock display that case rarely heats: a restart drops the link and the module
goes to Standby (heater target 0), so the change is defensive (T-19 (#111)).

## 1. Result

The controller firmware builds for the STM32F411 BlackPill with 107 added lines in 10 existing files, one new env, one
build script and a 12-file shim library of about 500 lines; the fault-path fail-safe (T-04) added one source file, a pin
header beside the config and three small headers in the shim, the task watchdog (T-05) one source file, two shim
headers and a guarded mark in four task loops, and the bring-up diagnostics (T-06) one source file, two shim headers and four
guarded counter updates in the ADC task; the non-blocking log (T-17) two shim headers and a host test. Flash use is 155,628 B of
524,288 B (29.4%), static RAM 21,604 B of 131,072 B (16.5%) with the diagnostics (151,956 B and 21,260 B without). The stock ESP32 `controller` env is byte-identical to the baseline afterwards
(735,153 B), so the edits do not touch the existing targets. An independent code review of the shim found ten
run-time problems that compile cleanly; section 7 lists them and which are fixed.

What the build shows: fit (flash and RAM have large headroom) and porting surface (small, mostly API shims). What it does
not show: that any of it works. The hard part of this port is behaviour on the real chip (timing, interrupts, the
RTOS, the UART link), and that is the part nobody has run. See section 6.

## 2. Measurements (VERIFIED: PlatformIO build output and the linker map)

| Item | STM32 port | Stock ESP32-S3 `controller` |
|---|---|---|
| Flash | 154,340 B of 524,288 B (29.4%) | 735,153 B of 3,342,336 B |
| Static RAM (.data + .bss) | 21,604 B of 131,072 B (16.5%) | 61,812 B of 327,680 B |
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
watchdog (T-05) it was 153,404 B and 23,172 B; before the diagnostics (T-06), 153,716 B and 23,196 B. The diagnostics cost 2,424 B
of flash, 336 B of RAM and a 2 KB task stack from the heap. The non-blocking log (T-17) took the flash down by 512 B (the core's
`Print` class and its debug-UART `_write` are no longer linked, section 6) and the RAM up by 136 B (the bigger USB queue, 128 B,
and the drop counter). Dropping the UART OTA receiver (T-07) took 1,288 B of flash and 2,064 B of RAM (its two static request
buffers) and, from the heap, a 6 KB task stack and a 2 KB queue.

**RAM left for stacks and heap.** The linker script gives the FreeRTOS heap everything after `.bss` except 1 KB of main
stack and 512 B reserved heap: about 106 KB. Task stacks keep the ESP byte sizes (the shim converts to words), which for
this config is about 38 KB in the worst case (loop 8 KB, six 3 KB control tasks, link pump 4 KB,
`esp_timer` 1 KB, task watchdog supervisor 768 B, diagnostics task 2 KB, HX711 4.6 KB if a scale is fitted, idle and timer tasks 1.5 KB). That leaves roughly 70 KB for
queues, TCBs and every `new` (the heap is about 108 KB since T-07, 106 KB before; the figures above are the worst case, see section 10 for the measured ones). DERIVED; the real high-water marks are unmeasured on the chip (T-06 logs them, section 10) and the stacks are very likely too big.

**Dead weight removed (T-07):** the UART OTA receiver used to build and start with a 6 KB task stack, a 2 KB queue and two 1 KB
static request buffers, although every update is refused (`Update.h` shim). `fork/scripts/build/stm32_sources.py` now leaves out
`UartOtaReceiver.cpp`, and `UartOtaReceiverStm32.cpp` registers a small handler on the OTA channel that answers from the link's own
thread: no task, queue or state. It gives the display the same answers as before, because the display's updater waits for them: a
`BEGIN` gets `BEGIN_FAILED` with value 1, `DATA` and `END` get `BAD_STATE`, `ABORT` gets `OK`, a short `BEGIN` gets `MALFORMED`, and
anything else gets silence, as in the full receiver with the `Update` stand-in (`lib/NanoPbComm/src/uart/UartOtaRefusal.h`, host
test `test/fork/test_uart_ota_refusal`, 9 tests, 8 mutations caught). Without it the OTA channel would have no handler, the frame would be
dropped and the display's updater would sit through its retries before failing. T-02 already stops the display from asking.

## 3. What it took

Since T-43 the port is three libraries in `fork/stm32/lib/`, which only the STM32 envs add (`lib_extra_dirs`), outside `lib/`
because the shim's `freertos/*.h` would shadow ESP-IDF's in every ESP32 env: `compat` (the shims, force-included),
`runtime` (the controller's own code: fail-safe, task watchdog, fault traps, post-mortem, diagnostics, logs, slots) and
`boot` (the pure slot, link and update logic that the bootloader, the slot builds and the host tests share). The table below
lists the first files as they are named now.

New files:

| File | Purpose |
|---|---|
| `fork/stm32/lib/compat/src/esp_compat.h` | The shim, force-included into the project's own C++ sources: `ESP_LOGx`, `xTaskCreate` with ESP byte stack depths converted to words, `xTaskCreatePinnedToCore`, `portMUX_TYPE` and `portENTER_CRITICAL(&mux)` onto `vPortEnterCritical`, `std::mutex` on a FreeRTOS mutex, an `int`-mode `attachInterrupt`, a `Wire1.begin(sda, scl, clock)` shim, `ESP.restart()`, `heap_caps_*` |
| `.../esp_timer.h`, `esp_timer.cpp` | `esp_timer_get_time()` as a 64-bit clock and one-shot timers on a `HardwareTimer` (TIM3) plus a service task. Used by `ADSAdc` |
| `.../esp_compat.cpp` | A discarding `_write`, `ESP`, `gm_Wire1`, and a `yield()` that sleeps one tick so `delay()` stops spinning |
| `.../Preferences.h` | RAM-only stand-in. Nothing persists |
| `.../Update.h` | OTA stand-in that refuses every update |
| `.../NoBleServerTransport.h` | A transport that is never up, in place of NimBLE |
| `.../ExtensionIOXL9555.hpp` | The XL9555 address constants only, so `SensorLib` is not built |
| `fork/stm32/lib/runtime/src/gm_usb_log.cpp` | `gm_log` with its burst backlog, and `gm_usb_try_write` (the one non-blocking way to the USB port, T-17) |
| `fork/stm32/lib/runtime/src/gm_failsafe.h` | Declares `gm_failsafe_stop()` and the `GM_FAULT_*` reason codes, in C, for the two headers below |
| `fork/stm32/lib/compat/src/hal_conf_extra.h` | Read by the core's HAL config: turns `Error_Handler()` and `_Error_Handler()` into calls to the fail-safe stop |
| `.../STM32FreeRTOSConfig.h` | Read by STM32duino FreeRTOS in place of its default config: the defaults, plus `configASSERT` into the stop, stack-overflow check 2 and the malloc-failed hook |
| `fork/stm32/lib/runtime/src/gm_failsafe.cpp` | The fail-safe stop (interrupts masked, the four outputs driven off through GPIO registers, spin without watchdog reloads) and the handlers that end in it: NMI, HardFault, MemManage, BusFault, UsageFault, the two FreeRTOS hooks, `_exit()` |
| `fork/stm32/lib/runtime/src/gm_task_watchdog.h` | The task watchdog's interface: the mark slots and `gm_task_alive()`, which the control tasks call once per pass (a tick read and one 32-bit store) |
| `.../gm_task_watchdog_logic.h` | The task watchdog's rules and timeouts, pure, with host tests in `test/fork/test_task_watchdog` |
| `fork/stm32/lib/runtime/src/gm_task_watchdog.cpp` | The supervisor task (top priority, every 100 ms): reloads `IWatchdog` only while every mark is fresh, else calls the fail-safe stop |
| `.../gm_diag.h`, `.../gm_diag_logic.h` | The bring-up diagnostics' interface (ADC counters, task registry, start) and its pure parts (text builder, main-stack scan, per-second rate), with host tests in `test/fork/test_diag_logic` (T-06) |
| `.../gm_usb_log.h`, `.../gm_usb_log_logic.h` | The one non-blocking way to write to the USB port (`gm_usb_try_write`, T-17) and its pure room check and line framing, with host tests in `test/fork/test_usb_log_logic` |
| `fork/stm32/lib/runtime/src/gm_diag.cpp` | The diagnostics task (priority 0, not watched) and its counters (T-06, section 10) |
| `lib/GaggiMateController/src/GaggiuinoV3Outputs.h` | Heater, SSR2, pump and valve pins and on levels as compile-time constants: the one list both the config and the fail-safe use |
| `lib/GaggiMateController/src/peripherals/ThermocoupleFilter.h` | The STM32 build's thermocouple filter step (T-19): the first valid sample is taken as it is, every later one is averaged in with upstream's weights, bit for bit; host test `test/fork/test_thermocouple_filter` |
| `lib/NanoPbComm/src/uart/UartOtaReceiverStm32.cpp`, `UartOtaRefusal.h` | The refusing UART OTA receiver (T-07): the file compiles to nothing outside the STM32 build, the header holds the answers and is host-tested |
| `fork/scripts/build/stm32_sources.py` | Skips the BLE, display-client, UART-OTA-sender and full UART-OTA-receiver translation units, force-includes the shim into project code only, and renames the FreeRTOS library's own three fault handlers so the fail-safe's are linked |
| `[env:controller-stm32-blackpill]` | 63 lines of `fork/platformio.ini` |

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
| `ADSAdc.cpp` (again), `esp_compat.h`, `esp_timer.cpp`, `gm_task_watchdog.h` | Under `GM_STM32_DIAG` only (T-06): the ADC task counts its samples and the lateness of its wake-ups; `gm_xTaskCreate` notes every task it creates; `esp_timer` exposes a timer's deadline; `gm_task_alive()` keeps the longest gap between marks |
| `Max31855Thermocouple.h`, `.cpp` | Under `GM_PLATFORM_STM32` (T-19): a `filterSeeded` flag, and `loop()` filters through `thermocouple_filter::step()` in place of upstream's `0.2f * temp + 0.8f * temperature`. Upstream starts the filter at 0, so after a boot with the boiler at 93 C it reads more than 5 C low until the 14th sample, about 3.25 s, and the heater runs its PID on that once a setpoint arrives; the fail-safe resets the chip on purpose, so a hot boot is an expected path here. The include sits in the header so that no line of the `.cpp` moves above its `ESP_LOGE` calls, which embed `__LINE__`: the stock `controller` image built before and after differs only in the ELF hash it carries (`app_elf_sha256`, 32 B, which covers debug line info) and its trailing checksum and digest (33 B); its code and data are identical (`cmp` of the two `firmware.bin`) |

Only the `[[noreturn]]` edits and the `main.cpp` and `GaggiMateServer` hooks are more than one line each. The control
code (heater PID, pressure controller, pump, thermocouple, safety logic, protocol) is unchanged, except where the thermocouple
filter starts (T-19).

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
   `fork/stm32/lib/` and only the STM32 env adds it with `lib_extra_dirs` and `lib_deps`.
7. **Kernel critical sections before the scheduler starts** leave interrupts masked on Cortex-M, so setup must run inside a
   task, which is why `main.cpp` differs.

## 5. Stubbed or not ported

| Feature | State |
|---|---|
| BLE link | Not present. The display must be wired to J1 (USART2, PA2/PA3) |
| Controller OTA | Refused. Flash over USB DFU or ST-Link. A small receiver (`UartOtaReceiverStm32.cpp`) answers the display's requests with a refusal and keeps no task, queue or buffer (T-07, section 2) |
| Persistent settings (`Preferences`) | RAM only. The controller stores one blob, and only for dual-boiler machines, so a V3 never writes it |
| Add-on port, gear pump, LED controller, ToF | Probing compiled out. The drivers still link (SoftWire, overrides) and are unused |
| HX711 scale | Compiles. Its read loop (critical section, 24 clocks) is unreviewed on this core. Out of scope: the owner has no scale, and boot detection disables it (LEDGER L-140). Keep its pins: pin 0 is PA0 here |
| Status LEDs | `analogWrite`; the V3 config has no LED pins |
| Watchdog | Task watchdog (T-05, LEDGER L-147). Loop, heater, thermocouple, ADC and pump tasks, and since T-83 the brew and steam switch tasks (`DigitalInput`), mark themselves alive after each pass; a supervisor at the top priority checks the marks every 100 ms on the crystal-driven tick and reloads `IWatchdog` only while all are fresh. Timeouts: loop 2 s, heater 2 s, thermocouple 1 s, ADC 2 s, pump 1 s, each switch 2 s. Start-up (`setup()` until the loop's first mark) gets 15 s; after it, a task that has not marked yet gets its own timeout, so one that never starts is caught too. A stale mark calls the fail-safe stop at once (outputs off, `GM_FAULT_TASK_STALL`, task in `gm_stalled_task`), and `IWatchdog` (2 s nominal, 1.4 to 3.8 s over the LSI clock's 17 to 47 kHz, started in `setup()`) then resets the chip. Not run on the chip |
| Logging | USB CDC, dropped when no terminal is open or the line does not fit the transmit queue (T-17, section 6); no task ever waits for the host. USART2 is the display link. With `GM_STM32_DIAG` (on) the diagnostics task adds a few `[diag]` lines every 10 s (section 10) |

## 6. Run-time risks still open

- **ADC timing.** `ADSAdc` schedules conversions with `esp_timer` one-shots of about 100 µs to 1.4 ms. The shim runs them on a
  16-bit `HardwareTimer` and wakes a task, then does blocking I2C. At 500 SPS that is my estimate of 15 to 20% of the
  single core in I2C waits (not measured). Pressure control depends on it. T-06 logs conversions per second and late wake-ups
  (section 10); not yet read on the chip.
- **A stuck I2C bus and a frozen pressure reading: handled since T-72 (L-199), not yet on the machine.** The STM32 core never
  frees a stuck bus after boot, where the ESP32's driver does. After 3 failed ADC steps in a row the port resets I2C1 and
  clocks the bus free (NXP UM10204 3.1.16), at most every 0.5 s and backing off to 16 s (`gm_i2c_recovery_logic.h`). A
  reading with no sample for 100 ms is stale: the controller reports 0 bar, holds a pump with a pressure or flow target off,
  and after 1 s stops every output and sends error 66 to the module, which clears by itself after 1 s of samples again
  (`gm_pressure_guard_logic.h`, `fork/stm32/lib/runtime/src/gm_pressure_guard.cpp`). The task watchdog's ADC timeout is unchanged: a
  pass on a stuck bus still takes up to about 1 s before the recovery comes.
- **Ambiguous overload: fixed by T-07.** The build used to warn, at `ADSAdc.cpp:23` and `GaggiuinoV3Check.cpp:67`, that
  `Wire1.begin(uint8_t, uint8_t, uint32_t)` was ambiguous under ISO C++ between the shim's `GmTwoWire::begin(int, int, uint32_t)`
  and `TwoWire::begin(uint8_t, bool, bool)`; GCC picked the shim's, the one meant. The shim's overload now takes
  `(uint8_t, uint8_t, uint32_t)`, an exact match, and both warnings are gone (28 warning lines in a clean build before, 26 after:
  25 are the VL53L0X `boolean` typedef in `lib/overrides`, which this build does not use, and one is newlib's version `#warning`).
- **USB identity: fixed by T-07.** The env set `USB_MANUFACTURER` and `USB_PRODUCT`, which the core never reads; it reads
  `USB_MANUFACTURER_STRING` and `USB_PRODUCT_STRING` (`libraries/USBDevice/src/usbd_desc.c`). The binary held "STMicroelectronics"
  and "BLACKPILL_F411CE CDC in FS Mode" and no "GaggiMate" (searched in `firmware.bin`). The env now sets the two `_STRING` macros
  and `firmware.bin` holds "GaggiMate" and "GaggiMate STM32 controller" instead. VID and PID are unchanged, so the host driver
  binding is the same; only the name shown for the COM port changes (UNVERIFIED on a PC; Windows may keep showing the old name
  for a port it has already seen until the device entry is refreshed).
- **Main stack is 1 KB** (`_Min_Stack_Size = 0x400` in the variant linker script) and serves every interrupt, including
  the USB CDC stack's, with FPU frames. The newlib heap grows right up to it. T-12 read a margin of 672 to 800 B at idle (`msp`,
  section 10, LEDGER L-155). Since T-61 its lowest 32 B are an MPU guard, so an overflow faults instead of running into the heap
  (section 14).
- **Stack sizes are copies of ESP32 figures.** Cortex-M frames are smaller, but `printf`-style logging and `std::function`
  chains may not be. T-06 logs every task's least free stack (`stk`, section 10); read it before trusting or trimming. Since
  T-61 an overflow faults at the instruction that reaches a 32 B MPU guard near the stack's low end, not at the next task
  switch, and each task gives 48 to 72 B of its stack to it (section 14).
- **Zero-cross and pump drive.** PSM is plain Arduino API and ran on this chip in Gaggiuino, but not through this core,
  this RTOS or these interrupt priorities. Its interrupt can be held off by a kernel critical section. Since T-71 a watchdog
  drives the pump's gate low when the edges stop (section 16).
- **Several tasks write the USB CDC port**, which the core assumes has one writer, and `USBSerial::write()` spins while the transmit
  queue is full and the port is open (127 bytes by default, two 64-byte packets): a `gm_log` line over 127 bytes (the buffer is
  192) held its task for the milliseconds the host needs to drain it, and a host that has the port open but does not read (a paused
  terminal) held it for good, until the task watchdog stopped the controller (LEDGER L-149). **Fixed by T-17 (built, not run):**
  every write to the port, from `gm_log` and from the diagnostics, goes through one function, `gm_usb_try_write()`
  (`fork/stm32/lib/runtime/src/gm_usb_log.cpp`, rule in `gm_usb_log_logic.h`, host test `test/fork/test_usb_log_logic`). It checks
  `Serial.dtr()` and that `Serial.availableForWrite()` covers all of the line (text, CR and LF), and writes it, in one critical
  section (interrupts masked up to the kernel's ceiling, a few microseconds, the format work stays outside); with no host it does
  nothing, with no room the line is dropped and counted (`ldrop` in the `sys` record, `gm_log_dropped()`), and a task never waits.
  The queue is raised to 4 packets (`-DCDC_TRANSMIT_QUEUE_BUFFER_PACKET_NUMBER=4` in the env, 255 bytes usable, 128 B of RAM) so
  that the longest line (192 bytes plus CR LF) fits an empty queue; a `static_assert` in `gm_usb_log.cpp` keeps the two in step.
  Disassembly: `USBSerial::write()` has exactly one caller in the whole image, `gm_usb_try_write()`, after the room check. Because
  one critical section covers the whole write, two tasks can no longer interleave bytes or corrupt the queue's write index. The
  cost: a burst of lines faster than the host drains (64 bytes per millisecond at most) is cut off after the first 255 bytes.
  The `S` status command in the serial console was the case that hit it: 26 lines in a row in the V3 config (31 with a dual
  boiler), up to about 1.4 KB, of which a reading terminal got the first 255 bytes. **Paced by T-18 (built, not run):** the `S`
  branch (`GaggiMateController::handleSerialCommand`, under `GM_PLATFORM_STM32`) opens a burst with `gm_log_burst_begin()` and
  closes it with `gm_log_burst_end()`; in between, `gm_log` puts the loop task's lines, fully formatted, into a 2,048-byte backlog
  (`gm_usb_log.cpp`, pure part `gm_log_backlog_logic.h`, host test `test/fork/test_log_backlog`) instead of the transmit queue. After
  every pass the loop task calls `gm_log_burst_send()` (`src/controller/main.cpp`), which queues whole lines from the backlog
  through `gm_usb_try_write()` until one does not fit, and returns; the rest goes on the next pass. So the dump takes about 7 to 9
  passes of 250 ms (3 or 4 lines per 255-byte queue), the loop task never waits, and its mark is not delayed (the burst costs it
  the formatting of 26 lines, about the same as before). Until the backlog is empty, the loop task's other lines queue behind it,
  so the order holds; other tasks' lines go straight to the port as before and may appear between dump lines. If the terminal
  closes, the rest is discarded; a line that does not fit the backlog (several `S` in a row) is dropped and counted in `ldrop`.
  The ESP32 firmware is unchanged. Nothing in
  the controller prints to stdout (`printf`, `puts`); the shim now defines `_write` to discard, so the core's version, a
  blocking write to the debug UART, is no longer linked at all.
- **The PCB's driver stages** for PA15 (heater), PA1 (pump) and PC13 (valve) are unchecked, so whether a floating pin at
  reset switches anything is open. `setup()` now drives all four low first, which narrows the window to the bootloader and
  the first milliseconds. R-07 (no pull-down) applies unchanged.
- **Fault paths: unused vectors covered by T-15.** Since T-04 every fault ends with the outputs off (section 7, finding 3). An
  interrupt that the build enabled without a handler was the one exception: its vector pointed at the startup file's
  `Default_Handler` loop, which left the outputs at their last level until the watchdog reset the chip (1.4 to 3.8 s over the
  LSI clock's range, from the supervisor's last reload; T-05). Since T-15 the 32 vectors that pointed there are strong aliases of
  one handler that enters the stop like a fault (`unused-vector`, the record's IPSR names the vector; section 11). Nothing in
  this build is known to enable one.
- **A failed allocation now stops the controller** (malloc-failed hook), also where the caller would have coped with a null
  pointer. In this build a null from `new`, a FreeRTOS create call (the controller asserts on its queue) or the `Wire`
  buffers already ended in a stop or a spin, so no working path is known to be lost; the trade is deliberate.
- **A checked task that never starts now stops the controller** (T-05). The one known case: an ADC that does not answer at
  boot makes `ADSAdc::setup()` return before it creates its task, so about 2 s after start-up the supervisor stops the
  outputs and the chip resets, on every boot, where stock firmware would run on without pressure readings. A failing
  hardware check (about 13 s to its own restart) can be ended by the 15 s start-up budget instead, with the same reset.
  The trade is deliberate. The list of checked tasks fits the V3 config only; a config without a dimmed pump, an ADC or a
  MAX31855 would stop the same way.
- **The task timeouts rest on pass lengths read from the code, not measured** (T-27, L-163; watchdog rules in L-147).
  The longest normal gap is the heater's autotune control cycle (999 ms against a 2 s timeout); `Heater::loopAutotune()` marks the task at the start of
  every cycle because the full tune does not return to `Heater::loopTask()`. If a log line over a stalled USB terminal or a
  slow I2C bus stretches a pass past its timeout, the controller stops; the `gap` records of T-06 (section 10) show the real
  figures.
- **The fail-safe cannot hold the outputs off through a reset.** After the watchdog resets the chip the pins float through
  the bootloader until `setup()` drives them again (R-07), and if the fault repeats the controller restarts in a loop with
  the outputs off most of the time. Since T-15 the stop records why it stopped in the RTC backup registers and the next boots
  report it with the reset cause (section 11); a restart loop shows as `count` above 1.

## 7. Independent review

An Opus subagent read the shim, the guarded edits and the STM32duino core and FreeRTOS sources, read-only, and was asked
for places that compile but behave wrongly or unsafely. I checked its headline claims against the source before acting.

| # | Finding | Status |
|---|---|---|
| 1 | The 64-bit clock treated the core's backward steps (about 1 ms, with SysTick masked) as a 71.6 minute wrap. Would give `DimmedPump` an `elapsed` of about 4295 s and wind up the pressure controller | Fixed: only a jump of under half the range that lands below the last value is a wrap. CONFIRMED by the reviewer from source, not run |
| 2 | Every timer re-arm fired the interrupt at once (update flag left set by `setOverflow`, `resume()` does not clear it), so the service task at priority 5 would spin and starve the control tasks | Fixed: clear the update flag before `resume()`. `resume()`'s own comment and code disagree, which I confirmed. The flag-set half is the reviewer's reading of the HAL, not checked |
| 3 | The core's fault handlers blink `LED_BUILTIN` (PC13, the valve SSR here); `configASSERT` masks interrupts and spins with the outputs at their last level; the watchdog started only after setup | Fixed (T-04, 2026-12-06), built, not run: every path ends in `gm_failsafe_stop()` (`fork/stm32/lib/runtime/src/gm_failsafe.cpp`), which masks interrupts, drives heater, SSR2, pump and valve to their off level through the GPIO registers (`BSRR`, then push-pull and output mode, port clock enabled first) from the constants in `GaggiuinoV3Outputs.h`, and spins without feeding the watchdog. Covered: HardFault, MemManage, BusFault, UsageFault and NMI (each restarts the main stack at its top first), the core's `Error_Handler()` and `_Error_Handler()` (macros, as the build defines `NDEBUG`), a failed `configASSERT`, the FreeRTOS stack-overflow hook (check 2, newly on) and malloc-failed hook (newly on), and `_exit()`, where `abort()` ends. The map and disassembly show the vector table pointing at these handlers, the FreeRTOS library's blinking ones discarded, and 69 call sites reaching the stop (LEDGER L-142, L-143). Earlier: `LED_BUILTIN` is PB1, the watchdog starts first (since T-05 in `setup()`, before the scheduler), outputs are off at start. Unused interrupt vectors: covered by T-15 (section 6), which also records each stop for the next boot (section 11) |
| 4 | PA15 (heater) is JTDI with a pull-up after reset and is not configured until after the 5 s boot grace | Fixed in firmware (pins low first thing in `setup()`). Whether it ever reached the SSR depends on the PCB driver stage, which nobody has checked |
| 5 | `if (!Serial)` sleeps 10 ms per log call (`USBSerial::operator bool` calls `delay(10)`) | Fixed: `Serial.dtr()`. CONFIRMED |
| 6 | 1 KB receive buffer at 460800 baud is 22 ms, thinner than the 15 ms poll plus scheduling delay | Fixed: 4096 B receive, 1024 B transmit. Polling still 15 ms |
| 7 | A comment claimed the zero-cross interrupt is never masked; EXTI priority 6 is masked by BASEPRI | Comment fixed |
| 8 | `setOverflow` limit: the core multiplies in 32 bits, so the real limit is about 42 s, not 4000 s | Fixed: clamp to 40 s. CONFIRMED |
| 9 | newlib-nano prints nothing for `%f` | Fixed with `-Wl,-u,_printf_float` (+10 KB flash). The platform's own float flag was not found in the installed `ststm32`, so I used the linker flag |
| 10 | 1 KB interrupt stack; several tasks writing USB CDC | Open (section 6); T-06 measures the stack margin (section 10) |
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

Flashing (not yet done on this machine): the env uploads over the ST-Link wired to the owner's BlackPill (`upload_protocol =
stlink`, through OpenOCD, which PlatformIO downloads on first use). With the BlackPill's USB-C also plugged in, leave the
ST-Link's 3.3 V wire off. Then run

```powershell
python -m platformio run -e controller-stm32-blackpill -t upload
```

Without an ST-Link, set `upload_protocol = dfu`, put the BlackPill in DFU mode (hold BOOT0, tap NRST, release BOOT0) and run
the same command; PlatformIO's DFU upload uses `dfu-util`, which on Windows usually needs the WinUSB driver on the "STM32
BOOTLOADER" device (UNVERIFIED here). The alternative is the tool used for Gaggiuino updates: write
`.pio/build/controller-stm32-blackpill/firmware.bin` at `0x08000000` with STM32CubeProgrammer.

## 9. What would settle it

These are folded into PLAN phases 2, 4 and 5. In order of cost, none of which needs mains:

1. Flash the BlackPill in its socket with the machine unplugged from mains and read the boot log over USB CDC: hardware
   check, ADC detection, thermocouple.
2. Read the T-06 diagnostics (section 10: task stack high-water marks, free heap, main stack, ADC timing, mark gaps), then size the stacks.
3. Scope the zero-cross input (PA0) and the pump drive output (PA1) with a signal generator standing in for the mains
   zero-cross, before connecting any load.
4. Bring up the UART link to the headless display env and check the 460800 baud receive path under load.
   **Fallback: 115200 baud (T-19).** The other STM32 port of GaggiMate runs this same J1 link at 115200 because 460800 "caused
   signal issues" there (LEDGER L-156; its cable and module may differ from the owner's). Signs at 460800: `Dropped N invalid
   frames` warnings from `UartTransport` on either end, or `Link up` and `Link down` alternating. Both ends take their speed from
   one constant, `gm_uart::DEFAULT_BAUD` in `lib/NanoPbComm/src/uart/UartFraming.h`, so set it to 115200 there, rebuild and flash
   both `controller-stm32-blackpill` (ST-Link) and `display-headless-n16r8` (USB), and check that each log names the new speed
   (`Display link on UART ... @ 115200 baud` on the controller, `Controller link on UART ... @ 115200 baud` on the module). Two
   different speeds look like a link that never comes up. At 115200 the longest frame (1,040 B) takes about 91 ms on the wire,
   well inside the link's 1 s timeout, and the controller's 4 KB receive buffer holds about 350 ms (DERIVED). The constant is
   shared by every env, the stock ESP32 builds included: if the fallback stays, put it behind a build flag (TASKS rule 6).
5. Run the task watchdog (T-05) through a boot and a long idle and brew with no stop, and check that killing one task
   (debugger) stops the outputs within its timeout.

## 10. Bring-up diagnostics (T-06)

Built only with `-DGM_STM32_DIAG`, which `env:controller-stm32-blackpill` sets for now (the stock `controller` and the display
envs never see it); delete the flag from the env to build without. One task, `diag`, writes a record to USB CDC every 10 s
(`GM_DIAG_PERIOD_MS`) while a terminal has the port open, and nothing while none does. Not run on hardware: every number below
is what the code is built to log, and every threshold is DERIVED from the source or UNVERIFIED until T-12 reads a real log.
Capture the log with a reader that never stops draining the port, so that no line is lost to a full queue (LEDGER L-149; since T-17 a
reader that stops costs lines, not control).

**It must not slow the controller** (`fork/stm32/lib/runtime/src/gm_diag.cpp`):

- The task runs at priority 0, below every control task (all priority 1 or higher) and is not in the task watchdog's list. It
  runs only when no control task is ready and is preempted at once by any that becomes ready.
- It never waits for USB. A line is written only if the transmit queue (255 bytes since T-17, 127 before) has room for all of it
  (lines are at most 110 bytes), and the room check and the write run in one critical section (a few microseconds per line,
  DERIVED, 7 or 8 lines per record; `gm_usb_try_write()`, shared with `gm_log` since T-17), so no other task can take the room in
  between and `USBSerial::write()` never reaches its spin loop. With no room it sleeps 3 ticks and retries, at most 4 times, then
  drops the line and counts it (`drop`).
- It takes no lock a control task needs. The task watchdog marks, the ADC counters and the gap maxima are plain relaxed atomics,
  one writer each. A stack's margin is read with `uxTaskGetStackHighWaterMark()` on a handle noted when the task was created
  (`gm_xTaskCreate` in `esp_compat.h`, so no task-creating code was edited); it takes no lock and counts the untouched bytes of
  that stack, preemptible; for all stacks together that is about 1.5 ms of CPU per record (DERIVED: about 30 KB at 5 cycles a byte
  at 100 MHz). `uxTaskGetSystemState()` is not used: it measures every stack with the scheduler suspended. The heap reading takes
  newlib's malloc lock, which is `vTaskSuspendAll()` here, for one walk of the free list (tens of microseconds, DERIVED from the
  disassembly of `_mallinfo_r`) and one `sbrk(0)`.
- Cost to the watched tasks: `gm_task_alive()` gains one load, a subtraction and a compare. The ADC task gains two clock reads per
  wake-up (about 1 us each, so about 0.1% of the CPU at 1000 wake-ups a second) and the counter updates, so the lateness it
  measures includes about 1 us of its own.

**Format.** Every line is `[ms][I][diag] <record> key=value ...`, one record type per line; `grep "\[diag\]"` keeps them. Example
of the shape (invented numbers, not a measurement):

```
[10312][I][diag] sys n=1 up=10 msp=808 tasks=14 drop=0 ldrop=0
[10330][I][diag] heap free=63240 total=108444 min=63240 untouched=60904
[10345][I][diag] adc conv=499 wake=998 late=3 maxlate=1380 stall=0 err=0
[10361][I][diag] gap loop=258/258 heater=12/14 tc=253/254 adc=4/6 pump=18/19 brew=101/101 steam=101/101
[10377][I][diag] stk loop=5972/8192 taskwdt=520/768 diag=1380/2048
[10396][I][diag] stk Max31855Th=2216/3072 ADSAdc=2064/3072 Heater=2380/3072
...
```

**Fields and what is a problem.** "Bad" values are starting points from the code (DERIVED); change them after the first real log.

| Record, field | Meaning | Normal | Problem |
|---|---|---|---|
| `sys n` | Record number, from 1 | Rises by 1 | A jump: a record was lost (no host, or `drop`) |
| `sys up` | Seconds since boot | Rises by about 10 | It goes back: the chip reset (watchdog stop, a fault, power) |
| `sys msp` | Bytes of the 1 KB main (interrupt) stack never used since the `diag` task started, a few ms after the scheduler, counted above its 32 B guard (section 14). 992 is a stack nobody has touched | Several hundred | Under 256. 0: the stack reached its guard; one more push faults and stops the controller |
| `sys tasks` | Tasks in the kernel | 15 (V3 config): `loop`, `taskwdt`, `diag`, `postmortem`, `esp_timer`, thermocouple, ADC, heater, pump, two buttons, link pump, dispatch, idle, timer (DERIVED; T-15 added `postmortem`; T-07 removed the UART OTA task) | Fewer `stk` entries than `tasks`: a task was created without the shim |
| `sys drop` | Diagnostic lines dropped since boot because the USB queue had no room | 0 | Growing: the host drains slowly or not at all. The numbers are fine, lines are missing; see L-149 |
| `sys ldrop` | Log lines (`gm_log`, any task) dropped since boot because the USB queue had no room (T-17). Lines skipped because no terminal was open are not counted | 0 | Growing: the host drains slowly or not at all, or a task logs in bursts. The `S` dump is paced since T-18 and counts here only past the 2 KB backlog (several `S` in a row). Control is unaffected, log lines are missing |
| `sys lost` | Present only if tasks were created beyond the 16 the list holds | Absent | Present: raise `kMaxTasks` |
| `heap free` | Free heap now: free blocks inside newlib's arena plus the part never taken from RAM (`xPortGetFreeHeapSize()`) | Measured at idle on the owner's board (T-12, L-155): 41.2 to 41.4 KB. The earlier estimate of 58 to 66 KB (DERIVED) was wrong | Falling by more than a few hundred bytes between records while the machine idles: a leak |
| `heap total` | Bytes the heap may use: from the end of `.bss` to 1 KB below the top of RAM | About 108,400 (106,500 before T-07) | |
| `heap min` | Smallest `free` seen in any record so far | Close to `free` | |
| `heap untouched` | Bytes at the top of the heap that newlib has never taken from RAM. It only shrinks. The true low-water mark of `free` lies between `untouched` and `min` | Tens of KB | Under 8 KB: look; under 4 KB: problem. A failed allocation stops the controller (T-04), so running out shows as a reset |
| `adc conv` | ADC samples delivered per second over the interval (the first record averages since boot) | 500 (`adcRates = {500, 0, 0, 0}`) | Under 490, or over 505 |
| `adc wake` | Timer wake-ups of the ADC task per second: one at each deadline to request a sample, one 1.4 ms later to read it | About 1000 | Well above 1000: reads often not ready at 1.4 ms and retried after 100 us (wrong data rate or a slow chip) |
| `adc late` | Wake-ups in the interval more than 1000 us after the deadline of the timer that caused them (`GM_DIAG_LATE_WAKE_US`) | UNVERIFIED. The ADC task has the priority of the other control tasks, so a wake-up can wait for the next 1 ms tick; record the idle value in T-12 | More than about 5% of `wake`: find what holds the CPU (compare `gap`) |
| `adc maxlate` | Longest such lateness in the interval, microseconds | Under 2000 (the period is 2000, with 600 of slack after the 1.4 ms conversion) | 5000 or more: look. 10000 or more is a stall |
| `adc stall` | Since boot, samples 10 ms or more behind schedule, resynchronised (`missed` in the ADC task's own log) | 0 | Anything above 0: a hole of 10 ms or more in the pressure data |
| `adc err` | Since boot, I2C and ADC read errors (`errors` in that log) | 0 | Growing: bus or chip trouble. `stall` and `err` are added by the ADC task at its own 10 s report, so they lag up to 10 s and can step by two intervals at once |
| `gap <task>=w/b` | For each task the watchdog checks (`loop`, `heater`, `tc`, `adc`, `pump`, and since T-83 `brew` and `steam`): the longest time in ms between two of its marks, in the interval (`w`) and since boot (`b`). This is what the supervisor compares with the timeout (2000, 2000, 1000, 2000, 1000, 2000, 2000). Resolution one tick. A record that does not fit one line goes on in a second `gap` line | About 255, 12, 252, 4, 18, 101, 101 (DERIVED from the pass lengths in `gm_task_watchdog_logic.h`) | `b` above half the timeout (1000, 1000, 500, 1000, 500, 1000, 1000): the margin T-05 wanted is gone. Heater: autotune marks once per control cycle of up to 999 ms, which is normal then |
| `stk <task>=f/s` | Least stack ever free (`f`) and the stack's size (`s`), bytes. FreeRTOS fills a stack with a byte pattern; the diagnostics count what is still untouched from just above the task's guard (section 14), so `f` is what the task can still use, and as good as the code paths that have run. The 48 to 72 B below that (FreeRTOS's check bytes, alignment, the guard) are in `s` but never in `f` | | `f` under 256: problem; under 512: caution. An overflow stops the controller at the guard (T-61), or at the next task switch if a frame jumps over it (check method 2, T-04) |

Task labels in `stk` are the name up to `::`, at most 10 characters: `loop` (8192), `taskwdt` (768), `diag` (2048), `postmortem` (1024), `Max31855Th`,
`ADSAdc`, `Heater`, `DimmedPump`, `DigitalInp` (two entries) (3072 each), `esp_timer` (1024), `GaggiMateS` (4096), `GmDispatch` (6144),
`idle` (512) and `timer` (1024). The sizes of `idle` and `timer` are the FreeRTOS defaults read from
`FreeRTOSConfig_Default.h` (DERIVED); the others are the sizes the code asks for.

**Reading it (T-12).** Run the machine through a boot, a long idle, a brew, a steam, an autotune if the owner wants one, and a link
loss before trusting any `stk` or `gap` figure: they are maxima over the paths that ran. Size a stack to its used amount (`s - f`)
plus half again, and never less than that plus 512 B. `adc late` and `maxlate` have no known normal yet: write down the idle values
and the values during a brew in the ledger.

**Limits.** The diagnostics see only what the timers allow: `msp` starts a few milliseconds after the scheduler, `gap` has one-tick
resolution, a stack margin counts bytes that still hold the fill pattern (a deep frame that never wrote its whole span can hide).
`conv`, `wake` and `late` come from the ADC task's own view of its timer, not from a scope. With the host closed nothing is logged,
but the counters and maxima keep accumulating, so the first record after a terminal opens covers the whole gap.

## 11. Fault post-mortem and reset cause (T-15)

In every STM32 build (no flag). Not run on hardware. Code: `fork/stm32/lib/runtime/src/gm_postmortem.cpp`, the stop in
`fork/stm32/lib/runtime/src/gm_failsafe.cpp`, the pure rules and the line format in `fork/stm32/lib/runtime/src/gm_postmortem_logic.h`
(host test `test/fork/test_postmortem_logic`).

**What is kept, and where.** Every stop (section 7, finding 3: faults, NMI, unused vectors, `Error_Handler`, a failed
`configASSERT`, stack overflow, failed allocation, `abort()`, and the task watchdog's stall) first masks interrupts and drives the
four outputs off, as before. Only then does it write a record of 17 words into the RTC backup registers `BKP0R` to `BKP16R`: the
reason, the exception number (IPSR), for an exception the PC and LR it stacked and its EXC_RETURN, otherwise the address the stop
was called from, the fault status registers (CFSR, HFSR, MMFAR, BFAR), the stalled task, the overflowing task's name or, since
T-61, the name of the stack whose guard a fault hit, the uptime,
a stop count, a boot count, a seen flag, a magic word and a checksum. It needs no heap and no kernel and runs with interrupts still
masked: register reads, register writes, and reads of a stacked frame or a task name only after checking that they lie in RAM. The
backup registers are untouched by a system reset (the watchdog's, a software reset, NRST, a brown-out); only a backup-domain reset
clears them, which a power-off does if VBAT goes with VDD (how the BlackPill wires VBAT is UNVERIFIED; it does not matter for the
watchdog reset that follows a stop). A record counts only with the right magic and checksum, so registers that come up as zeros
or garbage report nothing. Nothing else in the build uses the backup registers. A `.noinit` RAM section would also survive the
watchdog reset, but the variant's linker script has none, and the heap starts right after `.bss`.

**At each boot.** `setup()` drives the outputs off (unchanged), then `gm_postmortem_boot()` reads the RCC reset flags and clears
them (`RMVF`), and checks the record: not valid, or seen by a host in an earlier boot: cleared, nothing to report; otherwise this
boot is counted in it (`boots`) and a copy is kept for the report.

**When it is reported.** A task `postmortem` (priority 0, 1 KB, not checked by the task watchdog) looks every 100 ms whether a
terminal has the USB port open (DTR). Each time one opens it, the task sends the report, a line at a time, each only if the whole
line fits the transmit queue (`gm_usb_try_write()`, T-17), else again 100 ms later; nothing waits for the host. The first time the
stop line goes out, the record is marked seen and the next boot clears it. Until then every boot reports it again, so a stop in a
boot with no terminal open is not lost; a new stop replaces the details and counts on in `count` while no host has seen the last
one. The report is three lines for an exception, two otherwise:

```
[6012][I][boot] reset=iwdg,pin csr=0x24000000
[6012][E][boot] stop=hardfault code=4 count=1 boots=1 upms=20007 ipsr=3
[6012][E][boot] pc=0x0800b5fa lr=0x0800b5eb exc=0xffffffed cfsr=0x00008200 hfsr=0x40000000 mmfar=0x60000000 bfar=0x60000000
```

or, after a clean boot, `[...][I][boot] reset=por,bor,pin csr=0x0e000000` and `[...][I][boot] stop=none`. (Values illustrative.)

| Field | Meaning |
|---|---|
| `reset` | The RCC reset flags of this boot: `iwdg` (the independent watchdog: after a stop, or a supervisor that stopped), `wwdg`, `software` (`NVIC_SystemReset()`, which `ESP.restart()` calls, e.g. after a failed hardware check), `lowpower`, `por` (power-on), `bor` (brown-out; a power-on sets it too), `pin` (NRST; every other reset sets it too, because the chip pulls NRST low itself). `csr`: the raw bits. |
| `stop`, `code` | The reason and its number (`GM_FAULT_*` in `gm_failsafe.h`): `assert` 1, `malloc` 2, `stack-overflow` 3, `hardfault` 4, `busfault` 5, `usagefault` 6, `memmanage` 7, `nmi` 8, `error-handler` 9, `exit` 10, `task-stall` 11, `unused-vector` 12. |
| `count` | Stops recorded since a host last saw a record. Above 1: a restart loop; only the last stop's details are kept. |
| `boots` | Boots that found this record, this one included. Above 1: boots went by with no terminal open. |
| `upms` | Milliseconds from boot to the stop. |
| `ipsr` | The exception active at the stop: 0 in a task (a task stall, an assert or `abort()` in a task), 2 NMI, 3 HardFault, 12 DebugMon, 14 PendSV (the stack-overflow hook runs in the context switch), 15 SysTick, 16 + n interrupt n (for `unused-vector`, which one: the `IRQn_Type` list in `stm32f411xe.h`). |
| `task` | `task-stall` only: the task whose mark was stale (`loop`, `heater`, `tc`, `adc`, `pump`; `supervisor` if the supervisor task could not be created). |
| `name` | `stack-overflow` only: the first 8 characters of the task's name. |
| `guard` | An exception that hit a stack guard (T-61, section 14): the first 8 characters of the running task's name, or `msp` for the main stack. Absent otherwise. |
| `at` | Not an exception: the return address of the call into the stop, just after the assert, `Error_Handler`, hook or watchdog check. `arm-none-eabi-addr2line -f -C -e .pio/build/controller-stm32-blackpill/firmware.elf <address>` gives the function and line; use the ELF of the build that ran. |
| `pc`, `lr` | Exceptions: the PC and LR the exception stacked. For a precise fault `pc` is the faulting instruction; for an imprecise bus fault (CFSR bit 10) it is later. 0 if the stack pointer did not point into RAM, or if the exception could not push its frame (CFSR bit 4 MSTKERR or bit 12 STKERR: a stack at its guard), so a stack overflow into a guard has no `pc`; `guard` and `mmfar` say where. |
| `exc` | EXC_RETURN: `0xfffffffd` or `0xffffffed` the fault came from a task (process stack; `e` with an FPU frame), `0xfffffff9` or `0xffffffe9` from an interrupt or from before the scheduler (main stack), `0xfffffff1` or `0xffffffe1` from inside another exception. |
| `cfsr`, `hfsr`, `mmfar`, `bfar` | The fault status registers at the stop (ARMv7-M: CFSR bit 9 PRECISERR and bit 15 BFARVALID for a bus fault, bit 16 UNDEFINSTR, bit 25 DIVBYZERO, bit 0 IACCVIOL (a fetch the MPU refused), bit 1 DACCVIOL and bit 7 MMARVALID (a load or store it refused, at `mmfar`) and bit 4 MSTKERR (the exception's frame could not be pushed) for a memory-management fault; HFSR bit 30 FORCED: a fault escalated to HardFault). Since T-61 MemManage, BusFault and UsageFault each have their own vector, so FORCED means a fault that could not be taken through it: with interrupts disabled, or inside a fault handler. Before T-61 every fault arrived as a forced HardFault. `mmfar` and `bfar` mean something only with their VALID bit set. For a call into the stop they are whatever the last fault left (normally 0). |

**How T-12 reads it.** Keep a terminal on the port and log it to a file (`python -m platformio device monitor` reopens the port
after the chip resets). After any restart the report is the first thing after the port reopens:

- `reset=iwdg,pin` and a `stop=` line: the fail-safe stopped; the reset is its own. Look up `pc` or `at` with `addr2line`.
- `reset=iwdg,pin` and `stop=none`: the watchdog reset the chip without a stop: the supervisor stopped running (or the chip locked
  up inside a fault handler before it could write the record).
- `reset=software,pin`: the firmware restarted itself (for example the hardware check's restart).
- `reset=por,bor,pin` and `stop=none`: power-on. `count` above 1 at any time: a restart loop.

**Faults on purpose (T-12).** Off by default: the trigger and its call are compiled only with `-DGM_STM32_TEST_FAULT`, so a normal
build cannot reach them (`gm_test_fault_poll` is absent from its symbol table). Build and flash a test build, then the normal one
again:

```powershell
$env:PYTHONUTF8 = "1"
$env:PLATFORMIO_BUILD_FLAGS = "-DGM_STM32_TEST_FAULT=1"   # 1 to 9, below
python -m platformio run -e controller-stm32-blackpill -t upload
Remove-Item Env:PLATFORMIO_BUILD_FLAGS                    # afterwards: build and flash the normal firmware
python -m platformio run -e controller-stm32-blackpill -t upload
```

The test build logs `[W][test] test-fault build: ...` at the loop's first pass. 20 s after boot (`GM_STM32_TEST_FAULT_DELAY_MS`),
in a boot that found no record, the loop task faults:

- `=1`, a bus error: a read from 0x60000000, where the F411 has no memory (no FMC). Since T-61 it arrives through BusFault:
  `stop=busfault ipsr=5`, `pc` = the `ldr` in `gm_test_fault_poll()`, `cfsr=0x00008200`, `hfsr=0x00000000`, `bfar=0x60000000`,
  `exc=0xffffffed` (or `0xfffffffd`). Before T-61 it was `stop=hardfault ipsr=3 hfsr=0x40000000`, as T-12 saw (LEDGER L-155). If
  the read does not fault, the next instruction is undefined and the record shows `stop=usagefault cfsr=0x00010000`.
- `=2`, task stall through the supervisor: the loop task blocks for good. Expected about 2 s later: `stop=task-stall task=loop
  ipsr=0`, `at` in the supervisor task, then `reset=iwdg,pin` 1.4 to 3.8 s after the stop.
- `=9`, a stall of another task (T-83): the loop task suspends the brew switch's task, which stops marking itself alive while every
  other task runs on. Expected about 2 s later: `stop=task-stall task=brew ipsr=0`, then the reset as for `=2`. T-83's bench
  stall test uses it, and `fork/sim-stm32/tests/safety.robot` runs it in the BlackPill sim.
- `=3` to `=8`, the fault traps of section 14 (T-61). Expected records:

  | Build | What it does | Expected record |
  |---|---|---|
  | `=3` | reads through a null pointer | `stop=memmanage ipsr=4`, `cfsr` with `0x00000082` (DACCVIOL, MMARVALID), `mmfar=0x00000000`, `pc` in `gm_test_fault_poll()` |
  | `=4` | divides a 32-bit integer by zero | `stop=usagefault ipsr=6`, `cfsr=0x02000000` (DIVBYZERO), `pc` = the `sdiv` in `gm_test_fault_poll()` |
  | `=5` | recurses in the loop task until its stack reaches the guard | `stop=memmanage ipsr=4 guard=loop`, `cfsr` with `0x00000082`, `mmfar` in the guard, `pc` in `gm_test_fault_descend()`; with MSTKERR (`0x10`, the exception's own frame landed in the guard) `pc=0` |
  | `=6` | calls into RAM | `stop=memmanage ipsr=4`, `cfsr=0x00000001` (IACCVIOL), `pc` = the RAM address (`ramCode`), `lr` in `gm_test_fault_poll()` |
  | `=7` | moves the loop task onto the main stack and recurses there | `stop=memmanage ipsr=4 guard=msp`, `cfsr` with `0x00000082`, `mmfar` in 0x2001FC00 to 0x2001FC1F, `exc=0xffffffe9` or `0xfffffff9`; `pc` as for `=5` |
  | `=8` | divides a 64-bit integer by zero | `stop=usagefault ipsr=6`, `cfsr=0x02000000`, `pc` in `__aeabi_ldiv0`, `lr` in `gm_test_fault_poll()` |

In both, the outputs must go off at the moment of the stop (check as in T-12). The boot after the fault reports it and does not
fault again; once a terminal has shown the report, press NRST to run the test again (that boot clears the record).

**Unused vectors (decision: pointed at the stop).** The 32 vectors that still pointed at `Default_Handler` in the T-15 build
(DebugMon, WWDG, PVD, TAMP_STAMP, RTC_WKUP, RTC_Alarm, FLASH, RCC, ADC, FPU, SDIO, SPI1 to SPI5, DMA1 and DMA2 streams 0 to 7) are
strong aliases of one handler in `gm_failsafe.cpp` that stops with `unused-vector`. Before, an interrupt enabled without a handler
spun at interrupt level with the outputs at their last level until the watchdog reset the chip, and left no trace; now the outputs
go off at once and the record names the vector. Checked in the build: no object or archive defined any of the 32 (nm over every
`.o` and `.a` of the build); afterwards the vector table (`.isr_vector`, 102 entries) has no entry at `Default_Handler`, whose
section the linker now discards, 32 entries at `gm_unused_vector`, and every other entry at the handler the core or a library
defines (EXTI, TIM1 to TIM5 and TIM9 to TIM11, I2C1 to I2C3, USART1, 2 and 6, OTG_FS; SVC, PendSV, SysTick; the five fault
handlers). The aliases cost no code. A library added later that defines one of these names either breaks the link (a strong
definition) or loses its vector to the stop (a weak one, which then stops the controller and says so in the record); repeat the
check (LEDGER L-152) when adding a library that uses interrupts.

**Exception entry.** The fault vectors now switch to a 512-byte stack of their own (`gm_fault_stack`) before they call the stop,
instead of restarting the main stack at its top as T-04 did, so a frame that a fault inside an interrupt stacked near the top of
the main stack is still intact when the stop reads its PC and LR. No memory is read before the outputs are off.

**Limits.** Not run. If writing the record faulted (it should not), the outputs would already be off and the chip would lock up
until the watchdog reset it, with no record. A stop before `setup()` has started the watchdog (a fault in a static constructor, a
clock that does not start) is recorded, but nothing resets the chip, so it is reported only after a manual reset. A power-off
may lose the record. The report goes only to a terminal that opens the port; a host that has the port open but does not read gets
nothing new, and the record is marked seen once its line is queued, not once it is read.

## 12. Log and serial console over J1 (SQ-03, T-25)

Built only with `-DGM_REMOTE_LOG`, set in `env:controller-stm32-blackpill` and `env:display-headless-n16r8` (no other env sees
it). The log still goes to USB CDC exactly as before; every line also goes to the module over J1, which serves it on Wi-Fi at
`/api/controller/log` and passes `/api/controller/console` back to the serial command handler. Design, wire format and stages:
[SQ-03](https://github.com/pvyleta/gaggimate/issues/88). Not run on hardware (stage 2).

**It must not slow the controller** (`fork/stm32/lib/runtime/src/gm_remote_log.cpp`):

- `gm_log`, the diagnostics' `write()` and the post-mortem reporter put each finished line into a 4 KB ring of whole lines
  (`gm_remote_log_append()`, `gm_remote_log_logic.h`): a copy of at most 194 bytes under BASEPRI, the same critical section as
  `gm_usb_try_write()`. A full ring drops its oldest whole lines and counts them; it never refuses or waits.
- `gm_log` now formats every line, USB host or not, so the ring holds the boot lines for the module: a `%f` line costs tens of
  microseconds (DERIVED), at the rate the code already logs.
- The server's pump task (priority 1) sends: at most one frame of up to 240 B of text per 50 ms, and only while the module is
  subscribed and USART2's transmit buffer (1024 B) has room for the whole encoded frame (253 B), checked with
  `availableForWrite()`. The core's `Uart::write()` spins while the buffer is full (`Serial.cpp:611-615` in the core), so this
  check is what keeps the pump task from waiting. Log frames go after the protocol's own sends in each pass.
- The diagnostics run while a terminal has the USB port open or the module is subscribed. The post-mortem report goes into the
  ring each time the module subscribes, as it goes to USB each time a terminal opens the port; the record is marked seen the
  first time its stop line goes to either.
- `CONSOLE` characters go into a 32-character queue that the loop task reads after `Serial` (`GaggiMateController::loop`), so a
  command from Wi-Fi is handled exactly like one typed on USB. The `S` dump's T-18 pacing is for USB; the ring takes the whole
  dump (about 1.4 KB) at once.

**Limits.** The log reaches the module only while J1 is up; with the link down, read the USB-C port as before. Lines logged while
no module is subscribed stay in the ring until it fills (about 4 KB, the newest kept). The ring's 4 KB and the frame buffers
cost 4,392 B of RAM.

## 13. Updating the BlackPill through the module (SQ-02 design, stage 0)

Design written 2026-12-07 for SQ-02 stage 0. Stage 1 (T-30) built the bootloader and the slot builds the same day; 13.15
records what was built and where it differs, and the bench that ran it on the board the same day. Stage 2 (T-31, 2026-12-08)
built the receiver and the module's side, not yet run; 13.16 records it. The owner's decisions D1 to D11
and the findings F1 to F6 are in [SQ-02 section 8](https://github.com/pvyleta/gaggimate/issues/87). This section turns
them into a design that stages 1 to 3 can build and test. Where the two disagree, D1 to D11 win and this section must be fixed.

**In plain words.** A small program of our own, the bootloader, takes the first 16 KB of the BlackPill's flash. It is only ever
written over the ST-Link. The rest of the flash holds two copies of the controller firmware, slot A and slot B. At every reset
the bootloader first switches the heater, SSR2, pump and valve off, then picks a slot and starts it. When the module starts and
sees that the controller runs a different build from the one the module carries, it asks the controller to reset into the
bootloader. It then sends its build over J1 into the slot that is not running, and the bootloader starts the new build on trial.
After a minute of healthy running with the module, the new build confirms itself. If it keeps crashing, or never confirms, the
bootloader goes back to the other slot, which nothing touched.

### 13.1 Chip facts the design rests on

| Fact | Status, source |
|---|---|
| Flash timings at 32-bit parallelism (2.7 to 3.6 V), typical / maximum: one word 16 / 100 us; a 16 KB sector 250 / 500 ms; 64 KB 550 / 1,100 ms; 128 KB 1 / 2 s. Endurance 10,000 erase cycles. This answers Q2. | VERIFIED: DS10314 Rev 8, Tables 45 and 47 |
| The internal 16 MHz clock (HSI) is within 1 % only at 25 C. From -10 to 85 C it can be 8 % slow or 4.5 % fast. That is too loose for 460800 baud next to a boiler, so the bootloader runs from the 25 MHz crystal (L-139): a divider of 3.375 gives 462,963 baud, 0.47 % fast. | VERIFIED: DS10314 Table 39; DERIVED: the divider |
| The watchdog's clock (LSI) runs at 17 to 47 kHz, 32 kHz typical. | VERIFIED: DS10314 Table 40 |
| There are 20 backup registers. A system reset or a power reset does not clear them, and they are powered from VDD or VBAT. Whether VBAT has a battery on the owner's BlackPill is not known, so nothing that must survive switching the machine off is kept there. | VERIFIED: DS10314 section 3.17; UNVERIFIED: VBAT |
| The F411's vector table has 102 entries (16 + interrupts 0 to 85). `VTOR` must be aligned to the number of entries rounded up to a power of two: 128 entries, 512 B. A 512 B header in front of the vector table keeps it aligned. | VERIFIED: PM0214 Rev 10 section 4.4.4, `startup_stm32f411xe.s`, `stm32f411xe.h`; DERIVED: 512 B |
| The chip's ROM bootloader cannot be reached over J1 (F1). | VERIFIED: AN2606 Rev 71 (LEDGER L-164) |
| STM32duino's `IWatchdog.begin()` writes the start key, then sets the prescaler and the reload value, so it takes over a watchdog that the bootloader already started. The controller calls it within milliseconds of `setup()` (`src/controller/main.cpp:41`), before its 5 s boot grace. | VERIFIED: `IWatchdog.cpp`, `main.cpp` |
| The STM32 core links an image to run at an offset with two board settings. `build.flash_offset` sets both `VECT_TAB_OFFSET` and the linker's `LD_FLASH_OFFSET`. `upload.maximum_size` sets `LD_MAX_SIZE`, and the flash length is `LD_MAX_SIZE` minus the offset. The core's `SystemInit()` writes `VTOR` only when `USER_VECT_TAB_ADDRESS` is defined, and nothing in the core or this repo defines it today, so an image at an offset keeps whatever `VTOR` it was started with. | VERIFIED: `framework-arduinoststm32/tools/platformio/platformio-build.py:149-160, 355`, the variant's `ldscript.ld`, `system_stm32f4xx.c:94-111, 179-180` |
| The module has two app partitions of 6.25 MB each (`default_16MB.csv`). Its image is about 3.09 MB, so two controller builds (about 2 x 160 KB) fit with about 2.8 MB to spare. | VERIFIED: partition file, build sizes; DERIVED: the sum |

These facts are written up in LEDGER L-165. The reference manual RM0383 could not be fetched, because it is larger than the
fetch tool's 10 MB limit. Three points would come from it, and the design depends on none of them:

1. That an erase stalls only reads from flash, so code that runs from RAM keeps going. 13.6 relies on this for keepalives only,
   and stage 3 checks it.
2. Whether a system reset stops a running watchdog. The bootloader sets the watchdog up first thing either way (13.7).
3. The sector addresses. They are ST's usual F4 layout (DERIVED), and the ST-Link log in stage 1 shows them.

### 13.2 Flash layout

| Region | Sectors | Header | Vector table | Room for the image |
|---|---|---|---|---|
| Bootloader | 0 (16 KB) | none | `0x08000000` | 16,384 B; the link fails beyond that |
| Slot A | 1 to 5 (16 + 16 + 16 + 64 + 128 KB) | `0x08004000` | `0x08004200` | 245,248 B |
| Slot B | 6 and 7 (128 + 128 KB) | `0x08040000` | `0x08040200` | 261,632 B |

The controller is 158,204 B today (T-27), 65 % of slot A, so slot A sets the size limit. Each build is linked for one slot. The
two builds of one commit differ only in their addresses.

### 13.3 Slot header (layout 1)

Each slot starts with a 512 B header, little-endian. The bootloader writes the fixed part when it installs an image. After that,
each flag word is written at most once, and nothing in the header is erased until the slot is installed again. A flag word
counts as set when it is not `0xFFFFFFFF` (erased), whatever it holds, so a write that a power cut tore still counts.

| Offset | Field | Written by, when |
|---|---|---|
| `0x000` | magic `0x31534D47` ("GMS1") | bootloader, last step of the install |
| `0x004` | layout version: 1 | bootloader, install |
| `0x008` | install sequence number: one more than the highest in either slot | bootloader, install |
| `0x00C` | image size in bytes | bootloader, install |
| `0x010` | image CRC-32, as the F411's CRC unit computes it: polynomial `0x04C11DB7`, start `0xFFFFFFFF`, 32-bit words, no reflection, no final XOR | bootloader, install |
| `0x014` | image MD5, 16 B, as sent in `BEGIN` and checked against the received image | bootloader, install |
| `0x024` | the slot the image was linked for: 0 = A, 1 = B | bootloader, install, from the image info block |
| `0x028` | version string, 64 B, padded with NUL (stamps such as `v1.10.0-gaggifree1-1-ge2871df-dirty` are 35 characters) | bootloader, install, from the image info block |
| `0x068` | CRC-32 of `0x004` to `0x067` | bootloader, install |
| `0x080` | confirmed | application, once (13.5) |
| `0x084` | rejected, holding the reason: 1 = crashed, 2 = never confirmed | bootloader |
| `0x088` | 10 boot words, one for each start of an image that is not confirmed. Each holds the cause of the reset before that start: 1 = clean, 2 = watchdog (a failed trial), 3 = watchdog while the bootloader ran (not the image's fault) | bootloader |
| `0x0C0` | 8 activation pairs (`ACTIVATE`, D8), each a new sequence number and its complement. A pair counts only if its two words match, so a torn pair is ignored | bootloader |
| `0x100` to `0x1FF` | reserved, left erased | |

The layout is defined in code by `fork/stm32/lib/boot/src/gm_slots_logic.h`, which wins over this table.
`fork/scripts/build/gm_slot_header.py` mirrors it, and `test/fork/test_slots_logic` checks the two against each other.

A slot is **valid** when all of these hold: the magic is there, the layout is 1, the header CRC matches, the size fits the slot,
the slot field names this slot, and the image CRC matches. The bootloader checks this at every boot; the CRC unit takes about
40,000 words, a few milliseconds. A slot's **sequence number** is that of its last matching activation pair, or else its install
number.

The **image info block** is how the bootloader knows what it received. The application carries an 80 B constant, aligned to 16 B:
two magic words (`"GMII"` and its complement), the block's version, the slot it was linked for, the highest header layout it
writes (1), and its version string. The bootloader finds the block while it reads the image back for the MD5 at `END`. It
refuses an image that has no block, is linked for the other slot, or writes a header layout newer than the bootloader knows
(13.6).

### 13.4 Boot decision

At each reset the bootloader first drives the outputs off and sets up the watchdog (13.7). It then reads the reset cause and
hands it to the application (13.8). Finally it runs one pure function, `decide()`. `decide()` takes the two headers, the mode
word and the reset cause, and returns which slot to start and which flag words to write. It has host tests, and nothing else in
the bootloader makes a decision.

1. If the mode word says **enter update**, clear it and wait for the module (13.6).
2. The **candidates** are the valid slots that are not rejected, highest sequence number first.
3. If the first candidate is **confirmed**, start it. If not, it is on **trial**:
   - This reset is a **failed trial** if it was a watchdog reset (`IWDGRSTF`) and the mode word does not say that the bootloader
     was running (D6). Power-on, brown-out, pin and software resets are not failures. Nor is a watchdog reset before the image's
     first start (no boot word yet), which cannot be its fault.
   - If the failures, this one included, reach **3**, write rejected (crashed) and go to the next candidate.
   - Otherwise, if all 10 boot words are used, write rejected (never confirmed) and go to the next candidate.
   - Otherwise, write the next boot word with this reset's cause and start the slot.
4. With no candidate left, wait for the module, with no time limit.

| Case | Slot A | Slot B | Reset | Result |
|---|---|---|---|---|
| Normal | confirmed, seq 4 | confirmed, seq 3 | any | start A |
| First boot of a new image | confirmed, seq 4 | valid, seq 5, no boot words | software | boot word "clean", start B |
| Trial crashed once | confirmed, seq 4 | seq 5, 1 boot word | watchdog | boot word "failure", start B |
| Trial crashed a third time | confirmed, seq 4 | seq 5, 2 failures | watchdog | reject B (crashed), start A |
| Machine switched off during the trial | confirmed, seq 4 | seq 5, 3 boot words | power-on | boot word "clean", start B |
| Trial never confirmed | confirmed, seq 4 | seq 5, 10 boot words | any | reject B (never confirmed), start A |
| Trial confirmed | confirmed, seq 4 | confirmed, seq 5 | any | start B |
| Update requested | any | any | software, mode "enter update" | wait for the module |
| Image cut short | confirmed, seq 4 | no magic | any | start A |
| Both unusable | invalid | rejected | any | wait for the module |
| Module went back to an older release | confirmed, seq 4, activation pair 6 | confirmed, seq 5 | any | start A |

To start a slot, the bootloader:

1. sets the mode word back to empty;
2. sets the watchdog to its longest timeout (prescaler 256, reload 4095: 22 s with the fastest LSI, 62 s with the slowest) and
   reloads it;
3. switches the clock back to the 16 MHz HSI and turns the crystal off;
4. resets the USART, DMA and CRC units through their RCC reset bits, stops SysTick and clears the NVIC;
5. sets `VTOR` to the slot's vector table, loads the stack pointer from it and jumps to its reset handler.

The output pins stay driven off. The application's `setup()` drives them off again as its first step.

### 13.5 Confirming a trial (D5)

The application confirms its own slot once, in the slot builds only (`GM_STM32_SLOTS`), when all of these hold:

- at least 60 s have passed since boot;
- every task watchdog mark has stayed fresh the whole time;
- the module's ping arrived within the last 5 s (`lastPingTime`). The module pings only when the protocol versions match (F2);
- pump and valve are off.

It then programs the confirmed word: unlock, 32-bit parallelism, one word, lock. That stalls the chip once, for 16 to 100 us
(13.1). This word is the only flash write the application ever makes (D2). If its own header is not valid, it writes nothing.

### 13.6 The update over J1

The module keeps upstream's sender, `UartOtaSender`, with its framing and its timeouts: 1.5 s for each answer, 10 s for `END`,
and 8 retries. Both ends add two commands, which D11 allows.

| Request | Bytes | The application | The bootloader |
|---|---|---|---|
| `INFO` (new) | `[0x05]` | answers from the two headers | answers from the two headers |
| `BEGIN` | `[0x01][size][md5]` | machine idle: outputs off, mode word "enter update", reset, **no answer**. Not idle: `BAD_STATE`, value 1 | starts or resumes the transfer into the free slot |
| `DATA`, `END`, `ABORT` | as upstream | `BAD_STATE` (`ABORT`: OK), as the refusal does today | as upstream, see the timing below. `ABORT` drops the transfer and the slot stays invalid |
| `ACTIVATE` (new) | `[0x06][slot][md5]` | as `BEGIN` | if that slot is valid, confirmed and not rejected, and holds that MD5: writes the next activation pair (one more than the highest sequence number), answers OK and resets |

For the application, **idle** means pump power 0, valve closed and heater setpoint 0, which is what the module's Standby sends.
Stage 2 checks that it does. In the slot builds this handler replaces the refusal receiver (T-07, L-150);
`controller-stm32-blackpill` keeps the refusal.

The **free slot** is the slot the application is not running from. In the bootloader it is the slot that `decide()` would not
start, or A when there is no candidate. Both ends use the same function. From bootloader v3 (T-58, waits for the T-54 reflash)
the bootloader refuses `BEGIN` with `BEGIN_FAILED`, reason 2, while the free slot holds the only confirmed image: that is the
case while the newest image runs on trial, and a transfer would erase the fallback before the new image had proved itself.

The `INFO` answer starts with the usual 6 B response, `[0x85][OK][layout 1]`, so a sender that reads only 6 B is not confused.
The rest is about 130 B:

- who answers: 0 = application, 1 = bootloader;
- the running slot (0xFF in the bootloader) and the free slot;
- the bootloader's version, a constant at a fixed address at the end of sector 0;
- for each slot: valid, confirmed, rejected and why, boot words used, failures, sequence number, size, MD5 and version string.

The bootloader speaks the transport's keepalive (F3): every 250 ms, or every 50 ms while it does not hear the module. It drops
frames on every channel except the OTA channel.

**Timing, settled (SQ-02 8.4 item 3):**

1. The application does not answer `BEGIN`. It resets into the bootloader, which is listening within milliseconds. The sender
   sends `BEGIN` again after 1.5 s, and the bootloader answers at once: nothing is erased at `BEGIN`.
2. A `BEGIN` with the same size and MD5 as the transfer under way is a duplicate, not a restart. It is answered OK and nothing
   is lost. The next `DATA` then arrives at the wrong offset and gets `BAD_OFFSET` with the expected offset, from which
   upstream's sender carries on. The same rule resumes a transfer after the module restarts. A `BEGIN` with another size or MD5
   starts again from offset 0.
3. Each sector is erased when the first `DATA` for it arrives, before that chunk is written. The slot's first sector holds the
   header and is erased first, so the slot is invalid from the first erase on. The longest wait for one answer is one 128 KB
   erase, up to 2 s, which is longer than the sender's 1.5 s. The sender then sends the chunk again. The bootloader answers the
   first copy when the erase ends and acknowledges the repeat again, which is upstream's rule for a repeated chunk. At most two of
   the eight retries are used.
4. The first `DATA` (offset 0, the vector table) is checked before anything is erased: the initial stack pointer must be inside
   SRAM and the reset handler inside the free slot. A build for the other slot is refused there (`WRITE_FAILED`).
5. The bootloader copies itself to RAM and runs from there, with its vector table in RAM. So during an erase it still receives
   and sends keepalives (DERIVED, 13.1), and the module's 1 s link timeout does not run out. If the bench shows otherwise,
   step 3 still carries the transfer, and the module only logs a link drop.
6. At `END` the bootloader reads the image back from flash for the MD5. MD5 of 160 KB takes about a tenth of a second at
   25 MHz (DERIVED), well inside the sender's 10 s. It finds the image info block, computes the CRC-32, writes the header's
   fixed part and then the magic, answers OK and resets 100 ms later. If a check fails, it answers `VERIFY_FAILED` with a reason,
   leaves the slot invalid and starts the newest valid slot.

A transfer of 160 KB takes about 160 chunks of 22 ms on the wire, plus the answers and 2 to 5 s of erases: about 10 s in all
(DERIVED; F6 estimated 10 to 20 s).

### 13.7 Outputs and watchdog during an update

- The bootloader's first instructions drive PA15 (heater), PA8 (SSR2), PA1 (pump) and PC13 (valve) low as push-pull outputs.
  All four switch their load on with HIGH (`GaggiuinoV3Outputs.h`). A host test keeps the bootloader's list equal to
  `GAGGIUINO_V3_OUTPUTS`. The pins float only from reset to these instructions. Today they float until the C runtime and the
  core's start-up reach `setup()`, which takes longer (R-07).
- Next it starts the watchdog and sets it to about 8 s (prescaler 256, reload 1000: 5.4 s with the fastest LSI, 15 s with the
  slowest), whether or not the reset left it running. Its main loop reloads it. That is longer than any single erase (2 s), so
  even a stalled CPU (13.6 step 5) cannot trip it.
- The bootloader never switches an output on. The heater stays off for the whole update, so the boiler temperature
  cut-offs have nothing to watch. The application's cut-offs, link-loss stop, fail-safe and task watchdog do not change.
- The application enters the bootloader only through `BEGIN` or `ACTIVATE`, only when idle, and only after `stopOutputs()`.
- While the bootloader waits for the module, it gives up after **30 s without a valid frame** (keepalives count) and starts the
  first candidate. With no candidate it keeps waiting, outputs off. Stage 2 counts update requests only (13.16).

### 13.8 Backup registers and reset flags

- BKP0R to BKP16R stay T-15's post-mortem record (F4).
- BKP17R is the mode word. The application writes "enter update" before it resets. The bootloader writes "in bootloader" while it
  runs and clears it just before it starts a slot. A watchdog reset while "in bootloader" is set is the bootloader's own and does
  not count against a slot.
- BKP18R holds `RCC_CSR` as the bootloader read it at this reset, and BKP19R holds its complement. The bootloader then clears
  the reset flags, so the next reset shows only its own cause. In the slot builds the post-mortem (`gm_postmortem_boot()`) takes
  the reset cause from BKP18R when BKP19R matches, and from `RCC_CSR` otherwise, as it does today. This is the only change to
  T-15.

### 13.9 What the module does at start (D1, D7, D8, D10)

Once after each module boot, the module checks the controller. It does this in a task of its own, so the web UI stays up, and
waits until J1 is up. The application acts only with the machine idle (D1), and since T-35 (13.18) the module keeps it idle
for the check: the startup mode, and the auto-wakeup's switch to Brew, wait until the check has decided, for at most 60 s
unless an install has started (13.18), so
at start the machine is still in Standby and the update goes ahead at once. While a transfer runs the module raises the same
`ota:update:start` and `ota:update:end` events as upstream's update.

1. Send `INFO`. If nothing answers, the controller has no slot support (the current refusal ignores unknown commands): log it and
   stop.
2. If the application answers and its running slot holds the module's build for that slot (same MD5), the controller is up to
   date: stop.
3. Take the free slot from `INFO`, and the module's build for that slot. If the free slot already holds that MD5:
   - and it is rejected, log the reason and stop. The module never sends a rejected image again on its own (D7);
   - otherwise it is an earlier confirmed image, for example after the module went back to an older release: send `ACTIVATE`
     (D8). If the bootloader refuses it because the slot's 8 activation pairs are used up, send the build into that slot
     instead, once, unless the other slot runs a trial (T-76, 13.18).
4. If the free slot holds another build, the only confirmed one, and the current build runs on trial, send `ACTIVATE` for the
   free slot first, wait for its application and plan again: the trial's slot is then the free one, and the confirmed build
   is never erased (T-58). The bootloader on the board (v2) would let the transfer erase it. If the switch back fails other
   than as busy (for example the slot has no activation left), send nothing and follow up the trial's slot as in step 6, so
   that a bootloader left waiting gets its `ABORT` (T-79, 13.18).
5. Otherwise send that build with `UartOtaSender::run()`.
6. After a transfer or an activation, send `INFO` every second until an application answers, which ends the check and lets the
   startup mode go (T-35), then every 10 s for up to 5 minutes in all, and log whether the new slot was confirmed or rejected.
   If the bootloader answers instead, it waits after a failure: send `ABORT` once if it holds a slot it can start, and
   otherwise send no `INFO` for 40 s at a time, so that asking never keeps it in update mode (T-37, 13.18).

If the machine is not idle when the check wants to send (the owner pressed Brew during the check, or the check took over 60 s),
the module waits for Standby, as before T-35. If the application refuses `BEGIN` or `ACTIVATE` because the machine is busy,
the module plans and tries again 5, 10, 20, 30, 30 and 30 s after each refusal, and only after that waits for its next start
(T-76, 13.18).

### 13.10 Failure cases

| Case | What happens | How it ends |
|---|---|---|
| Transfer cut: J1 unplugged, or the module stops | the bootloader waits, outputs off | after 30 s of silence it starts the newest valid slot. The half-written slot has no magic. The module sends again at its next start |
| Module reset mid-transfer | the module is back within seconds and sends `INFO`, then the same `BEGIN` | the duplicate `BEGIN` resumes the transfer (13.6 step 2) |
| Power cut during an erase | the sector may be half erased | the slot fails its magic, header CRC or image CRC. The other slot starts at power-on, and the module sends again at its next start |
| Power cut while writing the image or the header | no magic yet, or a torn magic | as above |
| Power cut while confirming | a torn confirmed word | counts as confirmed: the image had run 60 s in good health |
| Power cut while writing a boot word, the rejected word or an activation pair | a torn word | a torn boot word counts as a boot, not a failure. A torn rejected word counts as rejected. A torn activation pair is ignored, and the old order stays |
| Bad image: MD5, image info, wrong slot, newer header layout | refused at the first `DATA` or at `END` | the slot stays invalid and the newest valid slot starts. The module logs it and tries at its next start |
| Crash during a trial: fail-safe stop, fault or task stall | watchdog reset, one failure counted | at the third failure the slot is rejected and the other slot starts. The module logs it and does not send it again (D7) |
| Machine switched off during a trial | power-on reset, not a failure | the trial goes on. After 10 unconfirmed boots the slot is rejected |
| Rejected image | it stays in its slot with its MD5 and reason | the module skips it while it carries that MD5. A module release with a different controller build, or the ST-Link, moves on |
| Module back to an older release | the other slot may hold its build, confirmed | `ACTIVATE`, with no transfer. Otherwise a normal transfer. After 8 such switches the slot has no activation left: the module sends the build into it instead, which renews them (T-76) |
| Update while a trial runs | the free slot is the confirmed fallback | since T-58 the module switches back to the fallback with `ACTIVATE` and sends into the trial's slot, so a confirmed image always stays. Two slots cannot keep three images, and the unproven one goes. Bootloader v3 also refuses such a `BEGIN` |
| A bug hangs the bootloader | its watchdog resets it, not counted against a slot | if it repeats, only the ST-Link brings the board back. The bootloader is the one part the link cannot fix |
| No valid slot | the bootloader waits for good, outputs off | the module's start check sends the slot A build |

### 13.11 The frozen path (D11)

None of these may change between releases, or an older controller or bootloader can no longer be brought up to date:

- the J1 framing (COBS, CRC-16, 460800 baud) and the keepalive format;
- the OTA channel number (1);
- the command codes and request layouts of `BEGIN`, `DATA`, `END`, `ABORT`, `INFO` and `ACTIVATE`, and the 6 B response;
- the `INFO` layout. New fields may only be appended, under a new layout number;
- the version field of the controller's system info;
- the slot addresses, slot header layout 1 and the image info block;
- the meaning of BKP17R to BKP19R.

The bootloader is updated only over the ST-Link, so everything it reads is frozen by definition.

**Guard (T-33).** `test/fork/test_frozen_link` compiles upstream's `UartTransport.cpp` and compares what it sends and accepts with
recorded bytes: the framing, both keepalives and their timing, the OTA channel, the six requests, the answers, the chunk and
status values, the baud rate constant, a new command in upstream's list, and the version field in `gaggimate.proto` and
`.options`. Run it after every upstream merge. A failure is not a reason to update the bytes: either keep the old form in the
fork, or flash the bootloader and a slot over the ST-Link together with the module's new firmware, and record the new bytes
in that same commit. It does not check how `GaggiMateClient` opens the port (8N1), or the slot layout and backup registers,
which are the fork's own and which no merge touches.

### 13.12 Builds and files

- **`env:stm32-bootloader`** (new). No Arduino: CMSIS and the LL headers only, C++ without exceptions, RTTI or heap. Sources
  in `fork/stm32/bootloader/`. `board_upload.maximum_size = 16384`, so the link fails if the bootloader outgrows sector 0. F6
  estimated 6 to 10 KB: framing, MD5 (a small public-domain implementation), UART with DMA receive, flash, the CRC unit and
  `decide()`.
- **Shared pure headers**, host-tested. The slot header and `decide()` go in `fork/stm32/lib/boot/src/`, for the bootloader
  and the slot builds. `INFO` and `ACTIVATE` go in `lib/NanoPbComm/src/uart/` next to `UartOta.h`, because the module uses them
  too. The framing comes from `UartFraming.h` unchanged.
- **`env:controller-stm32-blackpill-a` and `-b`** (new), each `extends = env:controller-stm32-blackpill`. Slot A sets
  `board_build.flash_offset = 0x4200` and `board_upload.maximum_size = 0x40000`; slot B sets `0x40200` and `0x80000`. Both add
  `-DGM_STM32_SLOTS`, the slot number and `-DUSER_VECT_TAB_ADDRESS`, so that `SystemInit()` sets `VTOR` to the slot's vector
  table itself (13.1); the bootloader sets it before the jump as well. A post-build script writes `firmware.bin`, the image the module sends, and `slot.bin`,
  the header and image, confirmed, sequence 1, for the ST-Link. Uploading a slot env writes `slot.bin` at the slot's address and
  erases the other slot's first sector, so the flashed image is the only valid one.
- **`env:controller-stm32-blackpill`** stays as it is, linked at `0x08000000`. Flashing it over the ST-Link overwrites the
  bootloader and returns the board to today's layout. That is the way back from this whole feature.
- **Module.** A new `fork/scripts/build/build_controller_images.sh`, like `build_webui.sh`, builds the two slot envs one after the other.
  It copies both `firmware.bin` files into `src/display/controllerimages/` (git-ignored), with a generated header of their sizes,
  MD5s, version and commit. `env:display-headless-n16r8` gets `-DGM_CONTROLLER_SLOTS` and a pre-build hook modelled on
  `embed_webui_pre.py`. With no images, it builds without the feature and says so. With images from another commit than its
  own, it stops the build (D10). The images are linked into the module's firmware with `.incbin`, as `web_ui_blob.S` does, and
  the sender reads them straight from flash. `GM_OTA_NO_CONTROLLER_UPDATE` stays, so upstream's download path stays off, and no
  web UI change is needed (D1).
- **Release.** `fork/scripts/release/release_fork.sh --build` runs `build_controller_images.sh` before the module's build. What a release
  ships for the ST-Link, such as the bootloader and slot A as one file, is settled in stage 3 with RELEASES.md.
- The stock envs (`controller`, `display`, `display-headless-8m`) see none of this.

### 13.13 Tests and stage gates

- **Host tests** (stages 1 and 2):
  - `decide()` against the table in 13.4 and every torn-word case;
  - the header CRC and the image info parser;
  - the bootloader's receive state machine: duplicate `BEGIN`, resume, erase points, repeated chunk, the refusal at offset 0,
    the checks at `END`;
  - `INFO` encoding and decoding;
  - the output pin list against `GAGGIUINO_V3_OUTPUTS`;
  - the Python header writer against the C++ reader on one fixed image.
- **Stage 1 bench** (ST-Link, mains unplugged): flash the bootloader and the slot A build. The board boots normally through the
  bootloader. A T-15 test fault is still reported with the right reset cause, now read through BKP18R. An SWD poll shows the
  outputs off from the first instructions.
- **Stage 3 bench**: the interrupted updates in 13.10, with `fork/scripts/bench/outputs_poll.tcl` watching the outputs, and a check
  that keepalives continue during an erase (13.6 step 5).

### 13.14 For the owner to confirm

These numbers are the agent's proposal:

- 3 failed trials before a revert;
- 10 unconfirmed boots;
- confirm after 60 s;
- 30 s of silence before the bootloader gives up waiting;
- an 8 s watchdog in the bootloader.

One change touches existing code: in the slot builds, T-15's post-mortem takes the reset cause from BKP18R (13.8).

The owner answered "continue" on 2026-12-07, taken as these defaults (T-30).

### 13.15 Stage 1 as built (T-30, 2026-12-07)

Built, host-tested and run on the board on 2026-12-07, off mains (T-30 (#122), LEDGER L-168): the board boots through the
bootloader, a trial image confirms itself after 60 s with the module, a test fault reports `reset=iwdg` through BKP18R,
and SWD reads show the four outputs low. Since then the BlackPill runs bootloader v1 and slot A.

**Bootloader**, `env:stm32-bootloader`, sources in `fork/stm32/bootloader/`:

- No framework: the platform's bare builder, CMSIS registers only. `fork/scripts/build/stm32_bootloader_build.py` adds the CMSIS and device
  include folders of two packages the controller env already installs, the C++-only flags and `-nostartfiles`. It uses
  1,844 B of sector 0, about 11 %. PlatformIO's own size line says 0 B because the sections have their own names, so read the
  linker's `Memory region` lines instead. The info words `GMBL`, version 1, sit at `0x08003FF0`.
- `vectors.c` holds the 16 system vectors. `boot_start.cpp` holds `Reset_Handler` and the fault handler. Both run from flash,
  in the `.boot` section. `bootloader.ld` puts everything else (1,544 B of code, constants and data) in SRAM, loaded from flash.
  It also fails the link if there is a static constructor, if the info words are missing or if less than 4 KB of stack is
  left.
- `Reset_Handler` checked in the disassembly: the GPIOA and GPIOC clocks; then for PA15, PA8 and PA1 the `BSRR` reset bits
  (10th instruction), push-pull, no pull and output mode (22nd); then the same for PC13; then the watchdog (prescaler 256,
  reload 1000); then the copy and the call into SRAM through a long call. Nothing is read from SRAM before the copy. Each
  value is an immediate or in the `.boot` literal pool. After a change to `boot_start.cpp`, check this again with
  `arm-none-eabi-objdump -d -j .boot`.
- `boot_main.cpp`: the reset cause goes to BKP18R and BKP19R, the flags are cleared, and BKP17R is set to "in bootloader"
  (13.8). Then each slot is checked: `checkHeader()`, the vector table, and the image CRC with the CRC unit. Then
  `decide()` runs and its flag words are written, 32 bits at a time, skipping a word that is already set. Then the slot
  starts (13.4). An update request (BKP17R "UPDT", which nothing writes before stage 2) waits 30 s and then starts the first
  candidate. With no candidate it waits for good, with the outputs off.

**Slot builds**, `env:controller-stm32-blackpill-a` and `-b`, as 13.12:

- Slot A is 159,660 B of flash and 28,852 B of RAM. Its image is 160,180 B, 65 % of slot A. `SystemInit()` writes
  `VTOR = 0x08004200` (checked in the disassembly).
- `fork/scripts/build/stm32_slot_image.py` writes `slot.bin` after each build: confirmed, sequence 1. With `GM_SLOT_TRIAL=1` in the
  environment it leaves the image on trial instead. It also replaces the upload's `program` command: write `slot.bin` at the
  slot's address, verify it, erase the other slot's first sector (6 for A, 1 for B), reset. It refuses any upload protocol
  but the ST-Link, because another one would write the image over the bootloader.
- `src/controller/stm32_image_info.cpp` holds the image info block `gm_image_info`, which carries the version stamp, and
  `fork/stm32/lib/runtime/src/gm_slots.cpp` holds `gm_slots_poll()`, which the loop task calls after each pass. At the first pass it logs one line, for example
  `slot A: image v0.0.0-g..., seq 1, on trial, 1 boots on trial (0 failed), bootloader v1` (`v0` means no bootloader was
  found). After 60 s, the first time `GaggiMateController::slotConfirmReady()` is true, it writes the confirmed word and logs
  `slot A confirmed after N s`. `slotConfirmReady()` is true when J1 is connected, a ping or control message came within 5 s,
  there is no error, the pump power is 0 and the valve is closed. After the write it resets the flash data cache, which may
  still hold the erased word.
- Post-mortem: `gm_postmortem_boot()` takes the reset flags from BKP18R when BKP19R holds their complement, then zeroes both.
  An assertion keeps the record within BKP0R to BKP16R.

**Where the build differs from 13.1 to 13.14:**

- The bootloader also checks the image's vector table (`vectorTableFits()` in `gm_slots_logic.h`): the stack pointer must be
  in SRAM, and the reset handler must be Thumb code inside the image. `gm_slot_header.py` checks the same before it writes
  `slot.bin`. So the bootloader never jumps into an image that has a valid CRC but is not a program for that slot.
- `startSlot()` also turns the PWR clock off again. Stage 1 never leaves the 16 MHz HSI and has no UART or DMA, so it has no
  clock or peripheral of its own to undo.
- The version field is 64 B (13.3), and a watchdog reset before an image's first start does not count (13.4). Both changes
  were made earlier in stage 1.

**Flashing**, with the ST-Link connected and the machine unplugged at the wall:

```
python -m platformio run -e stm32-bootloader -t upload
python -m platformio run -e controller-stm32-blackpill-a -t upload
```

The first command writes sector 0 only. Until the second one runs, the bootloader finds no valid slot and waits with the
outputs off. The way back is `python -m platformio run -e controller-stm32-blackpill -t upload`, which overwrites the
bootloader.

### 13.16 Stage 2 as built (T-31, 2026-12-08)

Built and host-tested, **not flashed and not run** (T-31 (#123), LEDGER L-169). Stage 3 runs it on the board with the owner.

**Shared protocol**, `lib/NanoPbComm/src/uart/UartOtaSlots.h`: the command codes `INFO` (`0x05`) and `ACTIVATE` (`0x06`), the
`INFO` answer, the reason values that refusals carry, what the application does with each request (`appAction()`), and the
module's choice (`planUpdate()`). The `INFO` answer is 198 B: the 6 B response (`[0x85][OK][layout 1]`), then who answers,
the running slot, the free slot, the bootloader's version, and per slot its flags (valid, confirmed, rejected), reject reason,
boot words, failures, sequence number, size, MD5 and the whole 64 B version field. 13.6 estimated about 130 B with a shorter
version. `fork/stm32/lib/boot/src/gm_slots_ota.h` turns a slot header into that answer for both ends.

**Bootloader v2** (`BL_VERSION` 2; v1 was stage 1):

- `boot_main.cpp` drives PA2, J1's TX, to the UART's idle level (high) right after the reset cause, on every path. Before, the
  line floated from reset until the application opened USART2 about 5 s later, and for as long as stage 1's bootloader
  waited. Where `decide()` says wait, `boot::runUpdate()` takes over; stage 1's 30 s wait is gone.
- `boot_update.cpp`, the update mode: the 25 MHz crystal (HSI if it does not start), SysTick polled for milliseconds,
  USART2 at 460800 baud (`BRR` 54, 462,963 baud) with DMA1 stream 5 channel 4 filling a 4 KB ring, flash erase and program
  with read-back. The wait for an erase polls the link, so keepalives go on (13.6 step 5). A request that arrives while the
  flash is busy is dropped, and the sender's retransmit gets the answer to the first copy. That avoids a second answer that
  upstream's sender would take for the next chunk's. The update mode always ends in a reset, never in a jump, so the next
  boot's `decide()` runs on what is in flash.
- `gm_boot_link_logic.h`: UartTransport's frames and keepalive rules. One addition: it listens for 300 ms before its first
  keepalive, so that after the application's reset the module, still sending every 250 ms, is heard first. The first
  keepalive then already says the bootloader hears the module, and the module does not drop the link.
- `gm_boot_receiver_logic.h`: the receive state machine of 13.6 (duplicate `BEGIN`, erase on the first chunk of each sector,
  the vector table check at offset 0, repeated chunks, the checks at `END`, header fixed part then magic, `ACTIVATE` with the
  next activation pair) and `INFO`. `gm_md5.h`: MD5 after RFC 1321. `gm_slots_logic.h` gained the sector table,
  `freeSlotFor()` and `bootloaderVersion()`.
- 8,100 B of sector 0 (49 %); the linker's RAM line says 13,552 B including the copy to SRAM.

**Slot builds** (`GM_STM32_SLOTS`): `UartOtaReceiverStm32.cpp` answers on the comms task. `INFO` comes from both headers,
each checked as the bootloader checks it, with the CRC unit (`gm_slots_info()` in `gm_slots.cpp`). `BEGIN` and
`ACTIVATE` call `gm_slots_prepare_update()` in `main.cpp`, that is `GaggiMateController::slotEnterUpdate()`. It is idle when
the pump power is 0, the valve is closed, no heater has a setpoint and no autotune runs, and then it calls `stopOutputs()`.
Then `gm_slots_enter_bootloader()` masks interrupts, writes BKP17R "enter update" and resets, with no answer. If not idle,
the answer is `BAD_STATE`, reason 1 (busy). `DATA`, `END` and `ABORT` get what the refusal gives. Checked: the module's
Standby sends heater setpoint 0 (`Controller::getTargetTemp()` returns 0 in `MODE_STANDBY`). `controller-stm32-blackpill`
keeps the refusal.

**Module** (`GM_CONTROLLER_SLOTS`, `display-headless-n16r8`):

- `fork/scripts/build/build_controller_images.sh` builds `-a` and `-b` and copies their `firmware.bin` to
  `src/display/controllerimages/` (git-ignored). It refuses to run with `PLATFORMIO_BUILD_FLAGS` set, so a test-fault build
  cannot ride along.
- `fork/scripts/build/embed_controller_images_pre.py`, a pre-build hook after the version stamp, runs
  `fork/scripts/build/embed_controller_images.py`: it checks the pair with `gm_slot_header.py`'s checks and writes
  `controller_images_blob.S` (`.incbin` into `.rodata.embedded`, as the web UI is) and `controller_images.h` (sizes, MD5s,
  version). Images whose version is not the module's own stop the build (D10). With no images it writes a stub, warns, and
  the module does not update the controller.
- `src/display/core/ControllerSlots.cpp`, started from `src/display/main.cpp`: 13.9 in a task of its own. It waits for J1,
  sends `INFO` (three tries; no answer means no update support), runs `planUpdate()`, waits for Standby if the application
  answered, then sends `ACTIVATE` or the image between `ota:update:start` and `ota:update:end`, and asks `INFO` every 10 s for
  5 minutes. Each step goes to the serial log and, with `GM_REMOTE_LOG`, into the controller log at
  `/api/controller/log` as `[module] controller update: ...`.

**Where the build differs from 13.6 to 13.12:**

- **The 30 s give-up counts update requests, not keepalives** (13.7 said keepalives count). A module that stays connected but
  sends no request, for example after it gave up on an error, would otherwise keep the machine stopped in the bootloader
  until a power cycle. An `ABORT` makes the bootloader leave at once. With no slot that can start, it still waits for good.
- **PA2 is driven high from the bootloader on** (above). The application gets the chip as a reset leaves it, apart from the
  four outputs, the watchdog and this pin.
- **The module does not call `UartOtaSender::run()`.** Its OTA channel callback is private and keeps 6 B of each answer, too
  little for `INFO`, and changing it would move line numbers in a file the stock display builds compile. `ControllerSlots`
  takes the OTA channel over once J1 is up (upstream's sender is not used in this build, `GM_OTA_NO_CONTROLLER_UPDATE`) and
  does the same stop-and-wait with the same numbers: 1.5 s per answer, 10 s for `END`, 8 retries.
- **The bootloader is v2, and the `INFO` answer is 198 B** (above).
- Not done: `fork/scripts/release/release_fork.sh` does not call `build_controller_images.sh`. There are no releases (D-14); stage 3
  settled what ships (13.17).

**The T-30 link flapping.** While the stage 1 bootloader waited, the module logged `link down` and `link up` every 1 to 2 s.
The module counts the link up only after a frame that passes COBS and the CRC-16 and says the peer hears it
(`UartTransport::handleFrame()`), so it read valid frames from a wire that nothing drove: PA2 floated. Random noise passes the
CRC once in 65,536 frames, so the likelier source is the module's own keepalives coupling from its TX wire into the floating
RX wire of the same cable: an echo of its own keepalive says it hears itself. DERIVED from the code, not measured. Stage 2
removes the floating line (PA2 driven from the bootloader on, USART2 in the update mode) and speaks the keepalive while it
waits. Stage 3 checks that the link stays up with no flapping while the bootloader waits.

**Before stage 3.** The board runs bootloader v1 and slot A at `4966f5a`, whose receiver refuses everything and ignores
`INFO`. A module with this stage would log `no answer to INFO` and send nothing. So stage 3 starts by flashing bootloader v2
and a stage 2 slot A over the ST-Link (13.15's two commands), then a module built from a later commit, so its images
differ from the controller's.

### 13.17 Stage 3, the bench (T-32, 2026-12-08)

Run on the owner's machine with the owner, **mains unplugged** (`Detected ZC frequency: 0Hz` at every boot), the ST-Link and
the module's USB-C on the PC and **J1 connected the whole time**, also while the module was flashed (the owner will not unplug
J1: four loose wires at the module; L-167 flashed the same way). LEDGER L-171 has the figures. Builds: bootloader v2 and slot
A at `7c487d7`; module at `7c487d7` (the "older release") and at `8edc163` (images `8edc163`); a module at `6c5823a` carrying
crash-loop images. Modules were flashed with esptool from saved builds; the four outputs were read over SWD with
`fork/scripts/bench/outputs_poll.tcl`, the slot headers with `fork/scripts/bench/slots_read.py`.

**Start-up update (D1).** The module asks `INFO`, waits for Standby, and sends the build for the free slot: 161,268 B in 9 s
including the two 128 KB erases (about 1.6 s each, visible as the slow 10 % steps), with no `DATA` retry. `BEGIN` and
`ACTIVATE` are answered at the first retry after 1.5 s, as 13.6 step 1 says. The trial confirms after 60 s and the module's
follow-up logs `slot B runs v0.0.0-g8edc163, confirmed`. The link never dropped during a transfer, erases included
(keepalives from RAM, 13.6 step 5); it drops only for the 4 to 5 s the application takes to open the UART after the reset into
the new slot. The System page's data (`res:ota-settings`) gives the same version for both boards.

| 13.10 case | How it was staged | Result |
|---|---|---|
| Module reset mid-transfer | module held in reset 5 s at 64 % | it came back to `bootloader waits`, sent the same `BEGIN`, resynced from 0 to 103,424 and finished; verified, confirmed |
| Transfer cut, the module stops | module held in reset 40 s at 40 % | the bootloader started slot A 30 s after the last request; the module sent again from 0 at its start |
| Power cut during an erase | SWD reset 200 ms into the erase of sector 6, then of sector 7 (at 81 %), `fork/scripts/bench/reset_during_erase.tcl` | slot A started, slot B invalid; the module got `bad state` from the application, sent `ABORT` and stopped; it sent again at its next start |
| Power cut while writing the image | owner pulled both USB cables with slot B 40 % written (the module held in reset) | power-on reset, slot A started, slot B invalid; the module sent again |
| Machine switched off during a trial | owner pulled both USB cables 19 s into a trial | `reset=por,bor,pin`, a clean boot word, the trial went on and confirmed |
| Trial never confirmed | 10 SWD resets 15 s apart during a trial | 10 clean boot words, then `REJECTED (never confirmed)` and slot A |
| Crash during a trial | a slot B build that faults 20 s after every boot | two failure boot words, rejected (crashed) at the third crash, slot A |
| Rejected image | module restarted after each rejection | `holds this build, rejected ...: not sent again (D7)`; a module with another build replaced it |
| Module back to an older release | module `7c487d7` flashed over `8edc163` | `ACTIVATE` slot A with no transfer, activation pair sequence 3, confirmed (D8) |
| No valid slot | both slot headers erased over SWD | the bootloader waited; the module sent the slot A build; confirmed |

Outputs: all four low and driven (mode 1) in every bootloader wait, transfer, erase reset, crash loop and revert (one 60 s, one
240 s and several 60 to 150 s polls). The heater pin went high only in normal operation: the module starts in the owner's
startup mode, Brew, and the controller heated until Standby came, or after an install while the module was still in Brew.

**The T-30 link flapping is gone.** With bootloader v2 waiting and no slot, the link stayed up for over a minute with one
`down`/`up` pair 27 ms apart at the reset. While the ST-Link held the chip in reset to flash it (all pins floating) the module's
link flapped again every 4 to 5 s, which supports the floating-PA2 explanation (13.16).

**Findings.**

- **Startup mode Brew delays the update** (fixed by T-35, 13.18). The module waits for Standby while the application runs
  (D1). With the owner's `startupMode` Brew that is the 15 min standby timeout or a press of Standby. When the bootloader
  already waits (a module restart mid-update, no valid slot) the module sends at once, and after the install the machine
  carries on in the module's mode, as after a power-on. The bench sent Standby over `/ws` (`req:change-mode`).
- **The module's rejection note undercounts crashes** (fixed by T-35, 13.18). After three crashes it says `2 failed trials`:
  the third crash is written as the rejected word, not as a boot word, and the note counts boot words. Cosmetic.
- **One follow-up note did not appear.** After the 5 s reset case the trial confirmed (log and header) but the module did not
  log `slot B runs ..., confirmed`; the PC slept about two minutes later, and the same situation (module started while the
  bootloader waited) logged it correctly in the no-valid-slot case. Not reproduced.
- **The T-12 test fault fires once.** It skips the fault when the boot finds a post-mortem record, so a trial crashed once
  and then confirmed. `-DGM_STM32_TEST_FAULT_EVERY_BOOT` (test builds only, `gm_postmortem.cpp`) faults at every boot.

**Not staged, so not verified on the board:** a power cut during the confirm word, a boot word, the rejected word or an
activation pair (microsecond windows; host tests cover torn words); a bad image refused at the first `DATA` or at `END` (MD5,
wrong slot, newer layout; host tests only); an update while a trial runs; a bootloader that hangs; J1 pulled mid-transfer
(the module held in reset stands in). A real power cut during an erase was not timed: the SWD reset cuts the erase off the
same way, but with a software reset cause. Several power cuts within one trial were not done: one power cut and ten SWD resets
were.

**What ships (T-32 item 5, settled).** The module's embedded images are the controller's only update path (D10), and a module
built without them only warns. So if releases come back, `fork/scripts/release/release_fork.sh --build` must run
`fork/scripts/build/build_controller_images.sh` before the module, and its checks must refuse a module image that does not embed both
slot builds of the tag; its controller asset (the layout without a bootloader) should become the bootloader and slot A
images for the ST-Link. Not done now: there are no releases (D-14). Proposed as T-34.

**On the machine since 2026-12-08:** bootloader v2; slot A `7c487d7` (confirmed, activation sequence 3) as the fallback; slot
B `8edc163` (sequence 5, confirmed), running; module `8edc163`.

### 13.18 The update before the startup mode (T-35, 2026-12-08)

Two findings of the bench (13.17) that the owner wanted fixed (T-35 (#127), LEDGER L-173). Module only (`GM_CONTROLLER_SLOTS`, `display-headless-n16r8`):
no change to the `INFO` layout, the bootloader or the controller, and the stock display builds compile what they did.

**The startup mode waits for the check.** Upstream's `Controller::onSystemInfo()` applies the startup mode the first time the
application answers, about half a second before `ControllerSlots` asks `INFO`; with the owner's Brew the update then waited
for Standby. Now `Controller::onSystemInfo()` and `AutoWakeupPlugin::checkAutoWakeup()` (both upstream's files, a guarded
`#ifdef` each) ask `ControllerSlots::holdMode()` first. While the check runs, a mode other than Standby is held
(`src/display/core/StartupModeHold.h`, pure, `test/fork/test_startup_mode_hold`), and the machine stays in the Standby that
`Controller::setup()` starts in: `updateControl()` sends heater setpoint 0, pump power 0 and the valves closed, which is what
`slotEnterUpdate()` takes as idle. `ControllerSlots::loop()`, called from the Arduino loop (`src/display/main.cpp`) where the
startup mode used to be applied, switches to the held mode when:

- the check decides: up to date, rejected (D7), no answer to `INFO`, or the first `INFO` answer from an application after
  `ACTIVATE` or a transfer. That is the new build after its restart, or the old one after a refusal or a revert. The follow-up
  asks every second until then, and every 10 s after, as before; the hold does not wait for the 60 s confirm;
- or 60 s have passed since the first hold (`StartupModeHold::LIMIT_MS`) and the check has not sent `ACTIVATE` or `BEGIN`
  yet, so that a stuck check never keeps the machine cold. The check then waits for Standby, as before T-35. Since T-58 the
  limit does not cut an install short: from `ACTIVATE` or `BEGIN` until an application answers, the mode stays held, so it is
  never applied to whichever build answers first. The install ends on its own: the transfer gives up after its retries and
  the follow-up after 5 minutes, which bounds how long a controller that never comes back keeps the machine in Standby.

The held mode is dropped, and the machine stays in Standby, when something else decides first:

- any other change of mode (`controller:mode:change`): the owner pressing Brew or Standby, a plugin, the standby timeout. The
  owner's choice wins, and the update waits for Standby, as before T-35. The exception is the Standby that the module's
  disconnect path sets after a link loss during the install (`StartupModeHold::linkLost()`): it keeps the held mode (T-58;
  before, every Standby kept it, so the owner's Standby in the web UI was undone when the check ended);
- a link loss that the update did not cause (`controller:bluetooth:disconnect` outside the install phase), a controller
  error and an autotune start. Before T-35 each of them left the machine in Standby after the startup mode had been applied.
  From `ACTIVATE` or `BEGIN` until an application answers, the link drops on the controller's resets, and those drops keep
  the held mode. If one of these, or the owner's Standby, comes between `loop()` taking the held mode and the switch to it,
  `loop()` sees it in `StartupModeHold::cancels()` and goes back to Standby (T-58).

With a protocol mismatch nothing changes for the controller: the module drives nothing (`updateControl()` returns early),
`machineIdle()` counts the machine as idle, as before, and the startup mode waits the same way. Standby itself is never held:
a startup mode of Standby is applied at once, as before. Each hold, release and drop is a
`[module] controller update: ...` line in the controller log. Untouched: the boiler fill at start (`BoilerFillPlugin`, on
`controller:ready`) still starts its pump process at once; the check waits until it ends, a few seconds, since the pump is not
idle.

**The rejection note counts every crash.** `gm_uart_ota::failedTrials()` in `UartOtaSlots.h`: for an image rejected after
crashing, the boot words' failures plus the crash that rejected it, which the bootloader writes as the rejected word; for one
that never confirmed, its boots. Both notes (`run()`, `followUp()`) use it. `test_uart_ota_slots` runs the bootloader's own
`decide()` through a crash loop (3) and through 10 unconfirmed boots (10).

**The follow-up no longer keeps a waiting bootloader in update mode** (T-37 (#129), 2026-12-09, LEDGER L-197; module only,
behind `GM_CONTROLLER_SLOTS`). Every request on the OTA channel restarts the bootloader's 30 s give-up, `INFO` included
(`poll()` in `boot_update.cpp`). So the follow-up, which asks `INFO` every second until an application answers, kept a
bootloader that waits after a failure in update mode until its 5 minutes ended: about 5.5 minutes with the machine stopped
(outputs off) instead of 30 s. Such failures are a refused `ACTIVATE` (for example `REASON_NO_ACTIVATION_LEFT` once a slot's 8
activation pairs are used), a `BEGIN` with no answer or refused for its size, and a transfer cut short. The bootloader changes
only over the ST-Link (13.11), so the module stops holding it. `gm_uart_ota::followUpStep()` (`UartOtaSlots.h`) decides for
each `INFO` answer in the follow-up:

- from an application: ask again, as before;
- from the bootloader, the first time, while a slot is valid and not rejected: `ABORT`. The bootloader answers OK and resets
  100 ms later, and the next boot's `decide()` starts the newest valid slot, the one the give-up would have started;
- from the bootloader otherwise (no slot to start, or still waiting after the `ABORT`): no `INFO` for 40 s at a time. That is
  longer than the give-up, with room for the HSI fallback's 8 % (13.1), so the give-up runs if it can.

Why `ABORT` rather than only the silence: the stop ends within about a second instead of 30 s, and the module needs no
assumption about the bootloader's give-up time. The bootloader on the board (v2) already handles it as today's does
(`gm_boot_receiver_logic.h` is the same there), and it erases and writes nothing. It drops a transfer whose slot is invalid
from its first erase anyway, and after an install or an activation it changes nothing (`done_`). The silence stays as the
fallback, for a bootloader that did not get the `ABORT`. A bootloader with nothing to start gets no `ABORT`: it would only
reset into the same wait. The check at start does not use the step, because there a waiting bootloader, also one with no
valid slot, is what lets the module send at once (13.17); that path is unchanged.

Host tests: `test_uart_ota_slots` checks the step, and against the bootloader's own `decide()` for every slot state: every
wait that a reset would end by starting a slot gets the `ABORT`. `test_boot_receiver` runs the step against the bootloader's
real receiver: after a refused `ACTIVATE` the `ABORT` ends the wait with nothing erased and the old slot starts; after a cut
transfer the old slot starts; an `ABORT` after an install leaves the new slot in place; a bootloader with no valid slot gets
none. The BlackPill sim (`fork/sim-stm32/tests/followup.robot`, with `j1.py` in the module's place) shows the real bootloader still
waiting 40 s after a refused `ACTIVATE` with `INFO` every second, leaving at once on the `ABORT`, and leaving 30 s after a
single `INFO`. Not run on the machine. The switch back before a transfer (`revert()`) gets the same follow-up since T-79
(below).

**A refused update is tried again when it can succeed, and not at every start** (T-76 (#168), 2026-12-09, LEDGER L-210;
module only, behind `GM_CONTROLLER_SLOTS`; found by the review of 2026-12-09). Two refusals used to end the check until the
module's next start, and neither changes the bootloader, the slot builds or the `INFO` layout.

- **Busy.** The application refuses `BEGIN` and `ACTIVATE` with `BAD_STATE`, `REASON_BUSY` while a pump, valve or heater
  setpoint is on. The module waits for Standby before it asks, but with a protocol mismatch it cannot see the machine and
  sends it nothing (`machineIdle()` counts it as idle). After a web UI update in Brew to a module with another protocol, the
  controller kept the old module's brew setpoint, refused at once, and was idle 20 s later after its link-loss stop, with
  nobody asking again: the machine showed "Version mismatch" until a power cycle. Now the module plans and asks again 5,
  10, 20, 30, 30 and 30 s after each refusal (`gm_uart_ota::busyRetryDelayMs()`), about two minutes, which covers the stop
  (21 to 21.25 s after the last ping or the link coming up, up to 23 s on the HSI fallback's slow clock) by four tries, and
  then gives up until the next start. Each try goes through `nextPlan()` again, so it waits for Standby wherever the module
  can see the machine, and never reaches a process that runs; the check's phase goes back to "checking", so a held startup
  mode waits only up to its 60 s limit. Before each try the module waits for J1 to be up, since the stop mutes the link for
  2 s. Only the application answers `REASON_BUSY`: the bootloader's `REASON_TRANSFER_RUNNING` to `ACTIVATE` has the same
  value, so `gm_uart_ota::refusalOf()` counts a refusal as busy only when the `INFO` before came from the application, and a
  bootloader reached through the application's reset has no transfer to refuse for.
- **No activation left.** Each switch back to a build still in the other slot writes one of that slot's 8 activation pairs,
  which come back only when the slot is written again. The ninth was refused with `REASON_NO_ACTIVATION_LEFT`, and the
  module asked again at every start: at every power-on the controller reset into its bootloader, was refused, and came back
  on the old build (about a second since T-37). Now, on that refusal, the bootloader still waits (the receiver does not
  leave on it), and the module sends the build into the same slot at once: the transfer erases and rewrites the slot's
  header, which frees all 8 pairs, and the new copy starts on trial, as any install. Not when the other slot runs a trial:
  then the spent slot holds the only confirmed build, which bootloader v3 refuses to erase and v2 would erase
  (`gm_uart_ota::activateStep()`, checked against `gm_slots::lastConfirmed()` for every slot state). The module keeps the
  spent slot in its preferences (namespace `ctrlslots`: the slot, its sequence number and its MD5 as `INFO` reported them,
  and whether the transfer failed; `SpentSlot`). While `INFO` shows that slot unchanged, a later start does not send the
  `ACTIVATE` that would be refused: it sends the build if the other slot holds a confirmed build, does nothing while the
  other slot runs a trial (once the trial has confirmed itself, a later start sends), and does nothing at all once that
  transfer failed with the slot left as it was, until the module carries another controller build. The record is
  forgotten when the slot is written (an install gives it a new, higher sequence number; no activation can change a spent
  slot's) or the module carries another build for it. A transfer that fails after its first chunk has erased the slot, so
  the next start plans an ordinary transfer, which is retried at each start as before.

Host tests: `test_uart_ota_slots` checks the refusal's classification, the retry schedule and that it covers the link-loss
stop, the record, and the step, also against `gm_slots::lastConfirmed()` for every slot state in which the plan is
`ACTIVATE`. `test_boot_receiver` runs the fallback against the bootloader's real receiver: the refused `ACTIVATE` leaves it
waiting, the transfer of the same build into the same slot is taken without a reset, all 8 pairs are free afterwards, the
next start forgets the record, and once the copy has confirmed itself an `ACTIVATE` is taken again; with the other slot on
trial the module sends nothing, and the receiver would refuse the `BEGIN`. The BlackPill sim (`fork/sim-stm32/tests/refusals.robot`,
`j1.py` in the module's place) shows the real controller refusing `BEGIN` as busy while it heats with no pings, and taking
the module's fourth try after its link-loss stop, and the real bootloader still waiting after a `REASON_NO_ACTIVATION_LEFT`
refusal and taking a `BEGIN` at once. The sim has only the slot A image, so the fallback into the same slot is checked only
on the receiver. Not run on the machine.

**A refused switch back is followed up too** (T-79 (#170), 2026-12-09, LEDGER L-T79-1; module only, behind
`GM_CONTROLLER_SLOTS`). When the current build runs on trial and the free slot holds the only confirmed build, the module
first switches back to it with `ACTIVATE` (13.9 step 4). If that failed other than as busy, the check ended with no
follow-up. A refusal (`REASON_NO_ACTIVATION_LEFT`, for example) comes from the bootloader that the application reset into,
and the bootloader does not leave on it, so the machine stood stopped for the bootloader's 30 s, and every later start did
the same until the trial had confirmed itself or used its boots. Now every way out of the switch back other than success
or busy runs the follow-up on the trial's slot (`gm_uart_ota::followUpSlot()`): its `ABORT` starts the trial again at
once, and it watches the trial until it confirms itself, which lets the next start send. The refused slot is not kept as
a `SpentSlot`: that record holds only the module's own build for the slot (`keepSpent()`), and this slot holds another one;
each later start costs the idle controller a restart of a few seconds instead. Host tests: `test_uart_ota_slots` checks
the follow-up's slot for each plan and the whole case on the module's helpers; `test_boot_receiver` runs it against the
bootloader's real receiver: the refused `ACTIVATE` leaves it waiting, the follow-up's step is `ABORT`, nothing is erased or
written, and the reset starts the trial, the slot the follow-up watches. Not run in the BlackPill sim (the module's side is
not in it; `followup.robot` already shows the real bootloader leaving at once on an `ABORT` after a refused `ACTIVATE`) or
on the machine.

## 14. Fault traps (T-61, 2026-12-08)

**Why.** Every fault the Cortex-M raises already ends in the fail-safe stop (section 7, finding 3; section 11). Some bugs raise
nothing on this chip, and the firmware ran on with bad data and the outputs as they were:

- A read through a null pointer. With BOOT0 low the F411 mirrors flash at address 0, so the read returned the bootloader's
  bytes, and a call through one ran them.
- An integer division by zero returned 0 (`CCR.DIV_0_TRP` is clear after reset). On the ESP32, the platform the controller code
  is written for, it raises an exception.
- A stack overflow. FreeRTOS's check (method 2) looks only at a task switch, after the overflow has overwritten whatever lies
  below the stack (another task's control block, heap data); an overflow of the main stack ran into the top of the heap and
  nothing looked at all.
- A corrupted function pointer into RAM ran whatever lay there.

**What.** `fork/stm32/lib/runtime/src/gm_fault_traps.cpp`, `fork/stm32/lib/runtime/src/gm_fault_traps.h` and the pure parts in
`gm_fault_traps_logic.h` (host test `test/fork/test_fault_traps_logic`). In every STM32 build, no flag; `setup()` calls
`gm_fault_traps_enable()` right after `gm_postmortem_boot()`, before anything else can fault. Not in the bootloader.

| Trap | How | A hit ends as |
|---|---|---|
| Integer division by zero | `SCB->CCR` `DIV_0_TRP`. The run-time library's 64-bit division has no instruction to trap: for a zero divisor it tail-calls `__aeabi_ldiv0` (in libgcc a weak `bx lr`, so the result was a quiet 0 or all ones); the fork's `__aeabi_ldiv0` and `__aeabi_idiv0` divide by zero in hardware, which traps the same way, with the stacked LR in the code that divided. `UNALIGN_TRP` stays off: nanopb and packed structures make unaligned accesses on purpose, which the Cortex-M4 does in hardware | `stop=usagefault`, `cfsr=0x02000000` |
| Null guard | MPU region 1: 0x00000000 to 0x07FFFFFF (the boot alias of flash and the reserved space up to flash), no access, execute-never | `stop=memmanage`, `cfsr` with DACCVIOL and MMARVALID (`mmfar` = the address), or IACCVIOL for a call |
| SRAM execute-never | MPU region 0: 0x20000000 to 0x3FFFFFFF (SRAM and its bit-band alias) with the default map's attributes (normal memory, write-back, read and write) plus execute-never | `stop=memmanage`, `cfsr` IACCVIOL, `pc` = the RAM address |
| Main stack guard | MPU region 2: the lowest 32 B of the main stack (0x2001FC00 to 0x2001FC1F), no access | `stop=memmanage guard=msp` |
| Task stack guard | MPU region 3: 32 B near the low end of the running task's stack, no access, moved at every task switch (`traceTASK_SWITCHED_IN()` in `STM32FreeRTOSConfig.h` calls `gm_stack_guard_switch_in()` with the incoming task's `pxStack`): the first 32 B boundary at least 16 B above `pxStack`, so the 16 bytes FreeRTOS's check reads stay readable below it and still catch a frame that jumps over the guard | `stop=memmanage guard=<task>` |
| Own vectors | `SCB->SHCSR` `MEMFAULTENA`, `BUSFAULTENA`, `USGFAULTENA`, each at priority 0 (the reset value, written explicitly). The handlers existed already (section 11) | the record names the fault; HFSR FORCED only for one taken with interrupts disabled |

The MPU runs with `PRIVDEFENA` (the default map behind the regions; all code runs privileged, and the FreeRTOS port in use has
no MPU support of its own) and with `HFNMIENA` clear. Regions 4 to 7 are off. The stop (`gm_failsafe_stop()`, the exception
vectors, the stack-overflow hook) turns the MPU off right after the outputs are off, before it reads a stacked frame or a name,
and names the stack when `mmfar` lies in a guard (`gm_fault_traps_guard()`).

**Facts the design rests on.**

- `VTOR` is never 0. The core's `SystemInit()` (`system/STM32F4xx/system_stm32f4xx.c` in `framework-arduinoststm32` 4.30100.0,
  the file the core compiles) writes `VTOR = FLASH_BASE | VECT_TAB_OFFSET` whether or not `USER_VECT_TAB_ADDRESS` is set; the
  disassembly of `controller-stm32-blackpill` stores 0x08000000 there. (13.1 describes the CMSIS template, which guards the write;
  the slot builds set the flag anyway.) `gm_fault_traps_enable()` writes `VTOR = g_pfnVectors` itself before it turns the MPU on,
  so the null guard depends on nothing else. VERIFIED (source, disassembly).
- Vector fetches never go through the MPU: ARMv7-M ARM (DDI 0403C, B3.5, the MPU pseudocode on page B3-37) "if
  isvectortablelookup OR isPPBaccess then // bypass MPU for these accesses". The one ordinary read of the vector table is
  FreeRTOS's `prvPortStartFirstTask()`, which loads the first stack pointer through `VTOR`; with `VTOR` at 0x08000000 that read
  is outside the guard. VERIFIED (ARM text, FreeRTOS source).
- With `HFNMIENA` clear "the MPU will be disabled when in these handlers" (HardFault, NMI, FAULTMASK; MPU_CTRL, B3-40), and Table
  B1-10 (B1-45 and B1-46) gives "lock-up cannot occur" for a MemManage on data and for MSTKERR on NMI entry with `HFNMIENA == 0`. VERIFIED
  (ARM text).
- A fault while the exception entry pushes its frame is a derived exception: the entry gives up part way (B1-21, "PushStack() can
  abandon memory accesses"), and the derived fault is taken, or escalated to HardFault if it cannot pre-empt (B1-34). VERIFIED
  (ARM text).
- No code runs from RAM: `arm-none-eabi-nm` lists no function between 0x20000000 and 0x2001FFFF, and HAL's `__RAM_FUNC` flash
  functions are not linked. The hand-over to the bootloader for an update is `NVIC_SystemReset()`
  (`gm_slots_enter_bootloader()`), and a reset turns the MPU off. VERIFIED (nm, source).
- The heap stays below the main stack guard. `heap_useNewlib_ST.c` limits `_sbrk` to `_estack - configISR_STACK_SIZE_WORDS * 4`
  once the scheduler runs, and the library sets that to `_estack - _Min_Stack_Size`, the guard's base. Before the scheduler the
  limit is the stack pointer itself ("risky!" in its source); the allocations made then are the first tasks' stacks, and one that
  reached the guard would fault at its first use instead of overwriting the stack. VERIFIED (source); DERIVED (the margin).

**Lockup.** The chip locks up only on a fault at priority -1 or -2 (B1.5.15), and it must never sit there with the outputs on.

- HardFault and NMI run with the MPU off (`HFNMIENA` clear), so no guard can fault them. Their vectors read no memory before they
  switch the main stack to `gm_fault_stack`, as before.
- MemManage, BusFault and UsageFault run at priority 0 with the MPU on. A fault inside them escalates to HardFault, not lockup.
  Their vectors push nothing before they switch to `gm_fault_stack` (in `.bss`, under no guard), so a fault taken with the main
  stack at its guard still runs; the stop then drives the outputs off from flash tables and GPIO registers, and turns the MPU off
  before it reads anything else.
- With interrupts disabled (the stop itself, a few core routines), a fault escalates to HardFault, which runs with the MPU off.
- What remains is the case section 11 already had: a fault while the record is written, after the outputs are off; the
  watchdog resets the chip.

**What it costs.**

- Each task gives 48 to 72 B of its stack to the guard (16 check bytes, alignment, 32 B); the smallest idle margin T-12 read was
  432 of 512 B (`idle`, LEDGER L-155). The main stack gives 32 B (992 B usable; T-12 read 672 to 800 B free).
- Each task switch: one call, three register writes and a `DSB`, about 15 cycles.
- Flash +856 B, RAM +16 B (`controller-stm32-blackpill` 159,060 B / 28,868 B against 158,204 B / 28,852 B).
- The diagnostics no longer use `uxTaskGetStackHighWaterMark()`, which reads a stack from `pxStack` up and would read the running
  task's guard: `stk` counts from just above each guard (`vTaskGetInfo()` for `pxStack`), and `msp` from above the main guard
  (section 10).
- A stack overflow into a guard may record no `pc`: when the exception's own frame would land in the guard (MSTKERR), the stop
  leaves `pc` and `lr` at 0, and `guard` and `mmfar` say where it happened. In the sim the frame landed below the guard both
  times, and `pc` named the overflowing function.
- A 64-bit division by zero now stops the controller instead of giving a quiet result, like a 32-bit one.
- Test fault 1 now records `busfault` instead of a forced `hardfault` (section 11).

**Tests.** Host: `test_fault_traps_logic` (12 cases: the region encodings checked bit by bit against MPU_RASR, the guard
placement for every 8-byte stack alignment, which guard an address hit, the margin scan) and 3 more in `test_postmortem_logic`
(`guard=`, no frame after a stacking error). Sim: `fork/sim-stm32/tests/no_trap.robot` boots a normal image for a minute with no
handler hit, and `fault_traps.robot` one test-fault image (built by `fork/scripts/sim.sh stm32 test` into `.pio/build-faulttest`) with faults 3 to 8,
each of which stops through its own vector and leaves the expected record (LEDGER L-186). Faults on purpose: test faults 3 to 8
(section 11). Not yet on the machine: the bench steps are in T-61 (#153).

## 15. Heater runaway check (T-77, 2026-12-09)

**Why.** The controller stops the heater when the filtered boiler reading goes above 170 C (`MAX_SAFE_TEMP`), when a read
gives 0 C or below, and when half of the last 20 reads fail (`Max31855Thermocouple.cpp`). The code calls that "thermal
runaway", but nothing checked that the boiler warms while the heater runs. A thermocouple that has come off the boiler, or
whose wires have shorted together away from the tip, reads a valid room temperature: the PID holds 100 %, and nothing stops
the heater before the boiler's thermal fuse (if it is still in the circuit, LEDGER Q-16) or the module's standby timeout
(15 minutes by default, and it can be off). Upstream and Gaggiuino have the same gap.

**Shelved (T-95, D-T95-1, 2026-12-09).** The owner switched the check off for now. `GM_HEATER_RISE_TRIP` gates the check and no
env sets it; `GM_HEATER_RISE_GUARD` stays and builds only the latch hold below, which also covers the over-temperature
shutdown and the zero-cross fault. The log says once at start-up that the check is off, and `fork/sim-stm32/tests/heater_rise.robot`
pins that on the real image; its trip test is skipped. What this gives up: R-T95-1. To revive: T-77 (#169). The rest of
this section describes the check as built.

**What.** Behind `-DGM_HEATER_RISE_GUARD`, set in `controller-stm32-blackpill` and so in its slot builds. The decision is
`heater_rise_guard::Guard` in `lib/GaggiMateController/src/peripherals/HeaterRiseGuard.h`, pure, with the host test
`test/fork/test_heater_rise_guard`. `GaggiMateController::checkHeaterRise()`, at the end of `GaggiMateController.cpp` so that no
stock line moves, feeds it from the loop task after each `loop()`, about every 250 ms: the filtered reading,
`Heater::getDutyCycle()`, whether the heater is on (a setpoint above 0 or an autotune: the output keeps its last value in
Standby), and whether water is drawn (pump power above 0 or the brew valve open). On a trip it logs `Heater runaway: ...` and
calls `thermalRunawayShutdown()`, the over-temperature's own stop: heater, pump and valve off, latched until the controller
restarts, `ERROR_CODE_RUNAWAY` to the module, which shows "Temperature error, restart..." and goes to Standby. The existing
cut-offs, their thresholds and the tasks they run on are unchanged. Upstream could take it without the flag, with the call
inside `loop()` and the guard as a member.

**The latch.** The boiler, pump, relay and autotune handlers run on the comms task, at the same priority as the loop and
sensor tasks, with time slicing. One that has passed its `errorState` check can be switched out before it applies its
command; if a trip latches the error in that gap (this check on the loop task, or the over-temperature on the thermocouple
task), the command lands after the stop and turns the heater (or pump, or valve) back on. `thermalRunawayShutdown()` returns at
once while the error is latched, and every later command is refused, so nothing undid it (found by the Claude review of the
T-77 pull request; upstream has the same window for its own trips). So `checkHeaterRise()` first calls `holdRunawayLatch()`:
on every loop pass while `errorState` is `ERROR_CODE_RUNAWAY`, a setpoint above 0 or an autotune on either boiler, pump power,
or an open brew, refill or hot-water valve is stopped again with `stopOutputs()`, with one log line. No command gets past the
check once the error is set, so this closes the window within one loop pass, about 250 ms. The alternative of letting each
later trip stop the outputs again would close it only at the next trip (30 s for this check) and needs lines inside the
stock `thermalRunawayShutdown()`; re-checking `errorState` in every handler, or a critical section around each, needs lines
in upstream's handlers too.

**The rule.** While all of these hold, the reading has to rise 3 C above its lowest value in the window within 30 s. Each time
it does, a new window starts from the current reading; a sample where one of them does not hold closes the window.

- The heater is on and its output is 90 % or more.
- The pump has no power and the brew valve is closed.
- The reading is above 0 C and below 95 C.

**Why these numbers.** From the boiler's response on this machine (LEDGER L-167) and a model of it in the host test.

| Number | Why |
|---|---|
| 90 % | A sensor off the boiler reads tens of degrees below the setpoint, so the PID saturates (with Kp 30 per C, 100 % at 33 C below). Holding brew temperature takes about 7 %. In the model the threshold moves the trip by 3 to 4 s against 50 %, and 90 % keeps the PID's own approach to the setpoint out of the check. |
| 3 C in 30 s | At full power the reading rose 1.48 C/s after 9 s of dead time and a 4.6 s lag (the T-27 autotune), so 3 C comes about 15 s after the heater goes to full, from cold or right after a shot. A model slowed to the PID heat-up of L-167 (0.8 C/s, 12 s of dead time) needs about 20 s. A longer window lets a boiler that the sensor cannot see heat for longer: in the measured model a sensor that comes off at brew temperature trips after about 36 s with the boiler near 146 C, about what Steam mode holds here (153 C); 40 s gives about 159 C, and 60 s about 185 C, where boiler thermal fuses often sit (184 C is a common rating; UNVERIFIED for this machine). 3 C rather than 2 C, so that the 0.25 C steps and noise cannot fake a rise, and a sensor hanging in the warm air next to the boiler has to climb at least 0.1 C/s to hold the heater on. |
| No water drawn | A flush at about 6 ml/s takes more heat than the 1,360 W heater gives, so the reading falls at full output for as long as it runs; shots and hot water (Water mode runs the pump) are the same. |
| Below 95 C | Above boiling the boiler loses heat as steam through the manual steam valve, which the controller cannot see; while steaming the reading falls, or settles at full output. The thermocouple sits on the boiler body, which the heater warms first, so it reads above the water; here about 8 C above it at brew temperature (the owner's offset). 95 C keeps the check 5 C below boiling. Brew temperature here is 101 C raw, so the check is off once the boiler is up to temperature, and a sensor that comes off soon reads below 95 C. |
| From the lowest reading | After a shot the reading can go on falling for the dead time while the cold water reaches the sensor. |

**Alternatives weighed.**

1. Marlin's two checks as they are. Its heating watch (after a setpoint increase, a rise of a few degrees within a period) is
   the check here, but armed by the output, not by a setpoint change: started only by a setpoint change it misses a sensor
   that comes off a boiler already at temperature. Marlin's second check (more than a few degrees below the target for longer
   than a period, once the target was reached) trips on every long shot, flush and steaming session.
2. An energy balance: compare the rise with the heat put in and require part of it. It would also catch a sensor that still
   sees part of the heat, but it needs the heater's wattage and the boiler's heat capacity for each machine, and the heat lost
   to water and steam, which the controller does not measure. A wrong value stops the machine in normal use.
3. A limit on the time at full output: simple, but steaming or shots back to back run at full output for minutes, so it would
   have to be long, and the stop would come minutes late.
4. Holding the check off when there is no mains (the zero-cross count), so that it stays quiet on the bench: the count is taken
   once at boot (`DimmedPump::setup()`), a boot without mains followed by mains has been seen (L-172), and a dead zero-cross
   circuit would switch the check off for good.
5. On the module: it sees the same readings, but its stop would depend on the link and on the module running.

**What it cannot see** (LEDGER R-26). A reading that rises with the heater, only too little or offset: a thermocouple resting
loosely on the boiler, a short close to it, an amplifier with a large offset. The boiler's thermal fuse is the last stop for
those (Q-16).

**Off mains.** With the machine unplugged and the BlackPill on USB or ST-Link power, the heater output warms nothing, so Brew
trips the check about 30 s after the heater goes to full. That is the check working, not a fault of the build. For benches
off mains keep the machine in Standby. A trial image that trips it before its 60 s confirm stays unconfirmed for that boot
(`slotConfirmReady()` needs no error); a power-off is not counted as a failed trial, so it confirms at the next boot on mains
(section 13.10).

**Tests.** Host: 32 cases in `test/fork/test_heater_rise_guard`. Two check the latch (`outputsBackOnWhileLatched()`, and the race
replayed step by step). Fifteen drive the decision directly (the trip at exactly 30 s,
3 C in time, 2.9 C not, the rise from the lowest reading, a falling reading, each condition that holds it off, a sensor in
error and NaN, the counter wrapping, a fresh start after a trip). Fifteen run it against the two boiler models with the
owner's PID gains, the 0.25 C steps and the controller's filter: the first heat-up from 20 C and from 5 C, a 60 s flush, a
2-minute shot, shots back to back, hot water, three minutes of steaming, steam from cold, an autotune from cold and from hot,
setpoint steps up and down, Standby and back; none trips, and no window runs past 16 s (measured model) or 21 s (slow model).
A sensor stuck at 30 C trips 30 s after the start, one that comes off at brew temperature 36 s after, and Brew without mains
30 s after. Ten deliberate mutations of the decision were each caught.

Sim: `fork/sim-stm32/tests/heater_rise.robot` runs the real slot A image in Renode with the plant (SQ-07 stage 4c) set to no
mains and the module stand-in sending a 93 C setpoint. The heater pin came on at 10.33 s virtual, the `Heater runaway` line
came at 40.39 s with the reading at 25.00 C, the pin went off 0.1 ms later, the stand-in heard error 4, and the heater did not
come on again. With mains, `plant.robot` passes with this build: the boiler heats at full power to 92.5 C in 64.7 s and holds
there with no trip; its link-loss test opens the valve, which holds the check off. Not on the machine: the bench steps are in
T-77 (#169).

## 16. The pump's gate when the zero-cross stops (T-71, 2026-12-09)

**The gap** (found by a code review on 2026-12-09; upstream has it too).

- GaggiMate's PSM (`gaggimate/PSM.Library` at `ae3718c`, a git dependency of `lib/GaggiMateController/library.json` with no
  pinned commit) writes the pump's gate, PA1, only in the zero-cross interrupt: at a deciding edge `calculateSkip()` calls
  `updateControl()`, which writes the pin; `set()` only stores the level. With the divider of 2 (about 100 edges a second at
  50 Hz, L-180) it decides at every second edge, and the gate keeps its level for the whole 20 ms mains cycle.
- PA1 lights the LED of OK2, a MOC3021M random-phase optotriac, through R1 (470 R), and OK2 fires TR1, a Z0107MN triac
  (L-011). While the LED is lit the optotriac fires the triac again whenever its current falls, so a gate left high runs the
  pump at full power on every cycle.
- If the edges stop while the gate is high and mains still reaches the triac (OK1 or one of its resistors failed, an open
  joint on PA0), every stop leaves the pin high: `DimmedPump::setPower(0)` from Standby or the end of a shot,
  `stopOutputs()` (the 20 s link-loss stop, the start of an update) and `thermalRunawayShutdown()` each only store level 0 for
  an edge that never comes. Only the fail-safe stop and a reset write the pin directly (`gm_failsafe.cpp`), and no task
  stalls, so the task watchdog does not fire.
- Gaggiuino's PSM (`banoz/PSM.Library`, branch `feature/timer` at `8a920d6`, which `gg-legacy`'s `platformio.ini` uses)
  restarted a hardware timer (TIM9, interrupt priority 0) at every edge and forced the gate low when it ran out: 6 ms at
  50 Hz, 5 ms at 60 Hz (`getCPS()` in `gg-legacy:src/peripherals/pump.cpp` calls `initTimer(cps > 110 ? 5000 : 6000)` after
  setting the divider). Every edge of a cycle that fires raised the gate again. With no edges the gate was low within 6 ms;
  the swap to GaggiMate lost that (LEDGER L-196).

**Options weighed.**

| Option | Gate high with no edges, at most | Normal pump drive | Notes |
|---|---|---|---|
| (a) Gaggiuino's timer: end every gate pulse 5 or 6 ms after its edge | 6 ms | Changes: 6 ms pulses where the gate is now held for the whole cycle | Ran on this board under Gaggiuino. Needs a fork of PSM, or a timer outside it that races PSM's writes. Before shortening the pulse, the triac's latching margin with the pump's inductive, half-wave load would have to be worked out. |
| (b) A zero-cross watchdog: a missing-pulse detector that cuts the gate and raises a fault when no edge came for 25 ms | 27 ms | Unchanged: while edges come, it never touches the gate | Standard missing-pulse detection. Needs no change to PSM: its weak `onPSMInterrupt()` hook and its `_thePSM` pointer are public. |
| (c) Both | 6 ms | As (a) | (a)'s change, for about 20 ms less, about one stroke of the pump. |

**Chosen: (b).** It leaves the drive the owner uses every day exactly as it is, needs no fork of PSM, and bounds an
uncontrolled gate to 27 ms, at most two strokes of the vibratory pump, where there was no bound before. It shortens no pulse,
so the triac's latching current does not come into it.

**How it works.** The rules are a pure header with host tests, `fork/stm32/lib/runtime/src/gm_zero_cross_logic.h`;
`fork/stm32/lib/runtime/src/gm_zero_cross.cpp` runs them, and `gm_zero_cross.h` is the interface. STM32 builds only
(`GM_PLATFORM_STM32`).

- **Edge.** `onPSMInterrupt()`, defined strong here (PSM's own is weak and empty), runs at every edge PSM accepts, after its
  4 ms debounce and before it decides. It records the time and, once a fault is latched, sets PSM's level to 0, so that the
  decision that follows leaves the gate off.
- **Tick.** `vApplicationTickHook()` (the STM32duino FreeRTOS defaults set `configUSE_TICK_HOOK` to 1, and the library's own
  hook is weak and empty) runs the check every millisecond, also while the scheduler is suspended. It reads PA1's output
  register and drives the pin low with one write to the port's reset register.
- **Lost.** An edge has been seen since boot and none came for more than 25 ms. That is two edges in a row missing at 50 Hz;
  at 60 Hz two or three, since the third is due at exactly 25 ms. One missing edge never trips it. With the tick's 1 ms steps
  the gate is cut 26 to 27 ms after the last edge. Lost stays set until the next edge, so the clock's wrap after 49.7 days
  cannot make an old edge look recent.
- **Cut.** A tick that finds the gate high while lost, before any edge was seen, or after a fault, drives it low.
- **Fault.** Raised once, and latched until a restart, when the gate was high while lost or before any edge, or when the
  pump is asked to run (a PSM level above 0) while lost after mains had been seen, that is two edges no more than 25 ms
  apart. The second case catches a detector that died while the machine was idle, at the next shot, and a shot at part power
  whose gate happened to be low when the edges stopped.
- **Before mains is seen** (no mains at boot, as on the bench, L-172): asking for the pump changes nothing and raises no
  fault, as before, because PSM cannot raise the gate without an edge. A single stray edge is not mains: the BlackPill sim
  gives one as PSM sets up PA0 and attaches its interrupt, and a first version of this rule took it for mains and reported a
  fault at the first pump request on the no-mains bench. Mains that comes on later arms the watchdog at its second edge.
- **Off commands.** DimmedPump holds its PSM as a `zero_cross::WatchedPsm`, whose `set()` hides PSM's and records whether the
  level is above 0 (the watchdog's demand). `DimmedPump::setPower()` then calls `cutGateIfOff()`: with level 0 the gate goes
  low at once, not at the next edge. That covers the module's Standby and the end of a process (power 0), `stopOutputs()`
  (the link-loss stop, an update's start, `slotEnterUpdate()`) and `thermalRunawayShutdown()`. The zeros of the pressure and
  flow control (`updatePower()`) still take effect at the next edge, so regulation is unchanged.
- **Report.** The loop task (`main.cpp`) takes the fault after each pass, logs what the watchdog saw
  (`[ZeroCross] No zero-cross edge for 26 ms with the gate high and the pump on: gate held off until restart`), and calls
  `GaggiMateController::zeroCrossShutdown()`.

**After a fault.** Latched until the controller restarts, like the thermal fault:

- The gate stays off: each edge zeroes PSM's level before PSM decides, and a tick that still finds the gate high cuts it.
- `zeroCrossShutdown()` runs `stopOutputs()` (heater, pump, valve and SSR2 off), sets `errorState` to `ERROR_CODE_ZERO_CROSS`
  and sends it. The code is 64, fork-only and outside `gaggimate.ErrorCode`, far above upstream's codes so that a code upstream
  adds later cannot take its value (`lib/NanoPbComm/src/GaggiMateComm.h`). While it is set the controller ignores boiler,
  pump, valve and autotune commands and sends the code again whenever the link comes up. A thermal fault already latched stays
  the one reported; a thermal fault that comes later replaces it, as it replaces any error today.
- The module ends the process, goes to Standby and shows "Unknown error"; its message names only the thermal code (T-89
  proposes a name). `gm.py status` shows `error=64`. A restart of the machine clears it.
- **Why latched.** On this board the controller and the zero-cross detector run from the same mains (the IRM-10-5 feeds the
  board), so edges that stop while the controller runs mean either a failed detector or a mains break shorter than the power
  supply's hold-up. The first needs a person; the second spoils the shot anyway, and a restart clears it. Without the latch, a
  detector that fails now and then would make the pump stutter with no message.
- **Why the heater too.** The module goes to Standby on any error, which turns the heater off anyway; the thermal fault does
  the same.
- A slot build on trial is not confirmed while an error is set (`slotConfirmReady()`), so a zero-cross fault in a new build's
  first minute leaves it unconfirmed, as a thermal fault would.

**Contexts.** The edge hook runs in the zero-cross interrupt (EXTI0, priority 6). The tick hook runs in SysTick, which
FreeRTOS's `xPortSysTickHandler()` enters with BASEPRI at the syscall ceiling (5); the hook raises it again itself. So no edge
can interleave with a tick check. Tasks write the demand with one store and take the fault inside `taskENTER_CRITICAL()`.
`cutGateIfOff()` runs after PSM's level is 0, so an edge that comes in between also leaves the gate low.

**If PSM changes.** PSM is not pinned. If it stopped calling `onPSMInterrupt()`, the watchdog would see no edge, and the first
gate PSM raised would be cut at the next tick and reported: no pump and error 64, not a pump left on. The sim test would fail
at its first pump run.

**What it does not cover.**

- Edges at the wrong time or noise edges (PSM's 4 ms debounce is the only filter; R-04).
- A gate path stuck on in hardware (a shorted optotriac or triac): no firmware can switch that off.
- The detector failing while mains stays on cannot be staged in the sim: its plant takes the pump's power away with the
  zero-cross. The firmware sees the same thing either way, no more edges with the gate high.

**Cost.** `controller-stm32-blackpill` 159,964 B flash and 28,888 B RAM, about 0.9 KB and 20 B more than T-61's figures
(section 14, with a version stamp one character shorter). The tick hook is 252 B of code and a few dozen cycles every
millisecond; its frame adds 32 B to the main stack's use during a tick.

**Tests.** Host: `test/fork/test_zero_cross` (20 cases) runs the rules with a model of PSM's interrupt (debounce, divider, level
accumulator): ten minutes of full power at 50 Hz and every power at 50 and 60 Hz never trip; one missing edge never trips;
edges that stop with the gate high are cut at 26 ms; an off command with no edge after it is cut; part power, an idle
detector, boot without mains, a stray edge, mains after boot, edges that resume after a fault, and the clock's wrap; 12
deliberate mutations of the rules are all caught. Sim: `fork/sim-stm32/tests/zero_cross.robot` (5 tests) uses the plant's
zero-cross and the module stand-in: full and half power for 10 s each with no trip; the plant's mains turned off with the
pump at full power, PA1 low 26 ms later, the fault logged and error 64 at the stand-in, and the gate staying low when mains
and pump commands come back; an off command and the link-loss stop each calling `gm_pump_gate_off()` with the gate still
high and leaving it low; no mains at boot with the pump asked for, no fault, then the pump running once mains comes. Not on
the machine: the bench steps are in T-71 (#163).
