# The STM32 port: GaggiMate's controller on the BlackPill

The controller half of the drop-in swap (D-11, fork/docs/README.md): GaggiMate's controller firmware built for the
STM32F411 BlackPill that already sits in the Gaggiuino PCB v3 socket, so the board, the BlackPill and the cables stay as
they are. Branch `master` (until 2026-12-07 `stm32-blackpill-spike`, named when this was a spike; D-13), env `controller-stm32-blackpill`.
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
link has a fallback to 115200 baud for T-13 (section 9, step 4). Both come from the other STM32 port of GaggiMate (L-156).
Flash 157,028 B and RAM 24,460 B; stock `controller` still 735,153 B and 61,812 B, its code and data byte-identical (section 3).
The filter change is in the image flashed for T-13 (L-157), which booted normally; a hot restart, the only case where it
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
| HX711 scale | Compiles. Its read loop (critical section, 24 clocks) is unreviewed on this core. Out of scope: the owner has no scale, and boot detection disables it (L-140). Keep its pins: pin 0 is PA0 here |
| Status LEDs | `analogWrite`; the V3 config has no LED pins |
| Watchdog | Task watchdog (T-05, L-147). Loop, heater, thermocouple, ADC and pump tasks, and since T-83 the brew and steam switch tasks (`DigitalInput`), mark themselves alive after each pass; a supervisor at the top priority checks the marks every 100 ms on the crystal-driven tick and reloads `IWatchdog` only while all are fresh. Timeouts: loop 2 s, heater 2 s, thermocouple 1 s, ADC 2 s, pump 1 s, each switch 2 s. Start-up (`setup()` until the loop's first mark) gets 15 s; after it, a task that has not marked yet gets its own timeout, so one that never starts is caught too. A stale mark calls the fail-safe stop at once (outputs off, `GM_FAULT_TASK_STALL`, task in `gm_stalled_task`), and `IWatchdog` (2 s nominal, 1.4 to 3.8 s over the LSI clock's 17 to 47 kHz, started in `setup()`) then resets the chip. Not run on the chip |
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
  section 10, L-155). Since T-61 its lowest 32 B are an MPU guard, so an overflow faults instead of running into the heap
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
  terminal) held it for good, until the task watchdog stopped the controller (L-149). **Fixed by T-17 (built, not run):**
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
| 3 | The core's fault handlers blink `LED_BUILTIN` (PC13, the valve SSR here); `configASSERT` masks interrupts and spins with the outputs at their last level; the watchdog started only after setup | Fixed (T-04, 2026-12-06), built, not run: every path ends in `gm_failsafe_stop()` (`fork/stm32/lib/runtime/src/gm_failsafe.cpp`), which masks interrupts, drives heater, SSR2, pump and valve to their off level through the GPIO registers (`BSRR`, then push-pull and output mode, port clock enabled first) from the constants in `GaggiuinoV3Outputs.h`, and spins without feeding the watchdog. Covered: HardFault, MemManage, BusFault, UsageFault and NMI (each restarts the main stack at its top first), the core's `Error_Handler()` and `_Error_Handler()` (macros, as the build defines `NDEBUG`), a failed `configASSERT`, the FreeRTOS stack-overflow hook (check 2, newly on) and malloc-failed hook (newly on), and `_exit()`, where `abort()` ends. The map and disassembly show the vector table pointing at these handlers, the FreeRTOS library's blinking ones discarded, and 69 call sites reaching the stop (L-142, L-143). Earlier: `LED_BUILTIN` is PB1, the watchdog starts first (since T-05 in `setup()`, before the scheduler), outputs are off at start. Unused interrupt vectors: covered by T-15 (section 6), which also records each stop for the next boot (section 11) |
| 4 | PA15 (heater) is JTDI with a pull-up after reset and is not configured until after the 5 s boot grace | Fixed in firmware (pins low first thing in `setup()`). Whether it ever reached the SSR depends on the PCB driver stage, which nobody has checked |
| 5 | `if (!Serial)` sleeps 10 ms per log call (`USBSerial::operator bool` calls `delay(10)`) | Fixed: `Serial.dtr()`. CONFIRMED |
| 6 | 1 KB receive buffer at 460800 baud is 22 ms, thinner than the 15 ms poll plus scheduling delay | Fixed: 4096 B receive, 1024 B transmit. Polling still 15 ms |
| 7 | A comment claimed the zero-cross interrupt is never masked; EXTI priority 6 is masked by BASEPRI | Comment fixed |
| 8 | `setOverflow` limit: the core multiplies in 32 bits, so the real limit is about 42 s, not 4000 s | Fixed: clamp to 40 s. CONFIRMED |
| 9 | newlib-nano prints nothing for `%f` | Fixed with `-Wl,-u,_printf_float` (+10 KB flash). The platform's own float flag was not found in the installed `ststm32`, so I used the linker flag |
| 10 | 1 KB interrupt stack; several tasks writing USB CDC | Open (section 6); T-06 measures the stack margin (section 10) |
| 11 | (Known before the review, section 5.) The watchdog was fed by the loop task only, so a dead heater, thermocouple, ADC or pump task went unnoticed while the loop ran | Fixed (T-05, 2026-12-06), built, not run: the five tasks mark themselves alive, a top-priority supervisor reloads `IWatchdog` only while every mark is fresh and calls the fail-safe stop on a stale one (section 5, L-147). Host tests of the rules pass, with 8 mutations caught |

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
   signal issues" there (L-156; its cable and module may differ from the owner's). Signs at 460800: `Dropped N invalid
   frames` warnings from `UartTransport` on either end, or `Link up` and `Link down` alternating. Both ends take their speed from
   one constant, `gm_uart::DEFAULT_BAUD` in `lib/NanoPbComm/src/uart/UartFraming.h`, so set it to 115200 there, rebuild and flash
   both `controller-stm32-blackpill` (ST-Link) and `display-headless-n16r8` (USB), and check that each log names the new speed
   (`Display link on UART ... @ 115200 baud` on the controller, `Controller link on UART ... @ 115200 baud` on the module). Two
   different speeds look like a link that never comes up. At 115200 the longest frame (1,040 B) takes about 91 ms on the wire,
   well inside the link's 1 s timeout, and the controller's 4 KB receive buffer holds about 350 ms (DERIVED). The constant is
   shared by every env, the stock ESP32 builds included: if the fallback stays, put it behind a build flag (TASKS rule 6).
5. Run the task watchdog (T-05) through a boot and a long idle and brew with no stop, and check that killing one task
   (debugger) stops the outputs within its timeout.

## The port in the former ledger

Facts: under *Facts from the ledger* below, those of the former ledger's section 6.

## Gap analysis: the owner's hardware versus GaggiMate

| Area | Owner's hardware | GaggiMate upstream | How the port covers it |
|---|---|---|---|
| Controller MCU | STM32F411 BlackPill, no radio | ESP32-S3 | STM32 port (L-137, D-11). No BLE, no controller OTA, RAM-only preferences. |
| Display unit | Generic ESP32-S3 N16R8 headless module on J1, UART GPIO17/18, SD breakout on 10 to 13 (L-135) | Headless PCB: UART 43/44, SD 39 to 42 | `env:display-headless-n16r8` sets the pins with build flags (D-10). |
| Link | J1, USART2 (PA2/PA3): 5 V, TX, RX, GND | UART (L-102) or BLE | UART only, same cable. Both ends change firmware together (L-134). |
| Thermocouple | MAX31855K on SPI1 | MAX31855 | Pin names only. |
| Pressure ADC | ADS1015 expected (L-041), 5 V, 0x48 | ADS1115 hardcoded (L-120) | Patched (D-07, L-127). Chip on U4 not yet read (Q-01). |
| Pump | Optotriac + triac, zero-cross, FALLING | PSM dimming, zero-cross, FALLING | Same scheme. Last PSM argument 4 versus 6 (L-122). |
| Heater, valve, SSR2 | PA15, PC13, PA8 | `heaterPin`, `valvePin`, `altPin` | Pin names only. SSR2 is the grinder relay (L-126). |
| Scale | None fitted on J8 (L-003) | Dual HX711, or a Bluetooth scale on the display | The hardware scale disables itself at boot (L-140). A Bluetooth scale can be added later without wiring. Weight targets without a scale use the virtual scale, enabled in the module's build (L-141, D-12). |
| ToF, LED controller | None fitted | Add-ons on the 4-pin peripheral port | Port disabled in the V3 config, probing compiled out (L-140). |
| Switches | PC14, PC15, dry contacts | `INPUT_PULLUP` inputs (L-123) | Pin names only. |
| Pressure transducer | Not checked (Q-11) | 0 to 16 bar by default | A setting (L-124). |
| Board detect | None | Divider on GPIO11 / GPIO40 | Skipped, with a hardware check instead (D-08, L-128, L-129). |
| Updates | Gaggiuino, flashed over USB | Web flasher and web UI OTA from upstream releases | USB only: DFU for the BlackPill, esptool for the module. The module's update check now follows the fork's releases and offers no controller update (L-145), but no release exists yet (T-03): keep flashing over USB. |

## Facts from the ledger

Each under its former ledger ID, as recorded.

### L-137

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (build), DERIVED (behaviour)

The controller builds for the STM32F411 BlackPill as `env:controller-stm32-blackpill`: a 12-file shim library under `fork/stm32/lib/` plus small guarded edits; the control code is unchanged. No BLE (`GM_NO_BLE`), so the display link is the J1 UART only; controller OTA is refused (`Update.h` stand-in); `Preferences` is RAM-only, which the V3 config never writes; add-on probing is compiled out. Logs go to USB CDC on the BlackPill's USB-C. Flash and RAM figures are in stm32-port.md section 2. Compiled and linked; never run, not even emulated. Run-time risks and review findings: stm32-port.md sections 6 and 7.

**Source:** `platformio.ini` `[env:controller-stm32-blackpill]`, `fork/stm32/lib/`, stm32-port.md

### L-139

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (installed core source), DERIVED (effect on a clone)

The STM32duino variant behind `board = blackpill_f411ce` assumes the WeAct board: STM32F411CEU6, 512 KB flash, 128 KB RAM, and a **25 MHz crystal** (PLLM 25, PLLN 192), unless the build defines `ARDUINO_BLACKPILL_F411CE_8M` (8 MHz crystal: PLLM 4, PLLN 100). The board file names the "WeAct Studio BlackPill V2.0" and defaults to `stlink` uploads, with `dfu` available; the env now sets `upload_protocol = dfu`. A BlackPill with another chip or crystal would run at wrong clocks (USB and UART baud off) or not fit (R-18).

**Source:** `framework-arduinoststm32/variants/STM32F4xx/F411C(C-E)(U-Y)/variant_BLACKPILL_F411CE.cpp:94-104`, `variant_BLACKPILL_F411CE.h:146-152`, `platforms/ststm32/boards/blackpill_f411ce.json`

### L-141

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (code, build), UNVERIFIED (accuracy)

Weight-target (volumetric) shots and the predictive stop. A weight source is needed: release builds accept a Bluetooth scale paired with the display or a hardware scale (`isVolumetricAvailable`). The stop is predictive: a linear fit over the last 4 s of weight projects what will still drip during the learned brew delay (clamped to 8 g), stops early by that much, and adjusts the delay after each shot. Builds with `-DNIGHTLY_BUILD` add a virtual scale: the controller's pump flow estimate counts as a weight source whenever the controller can dim the pump, which this board can. The estimate is `DimmedPump::getCoffeeVolume()` (the pressure controller's coffee output estimate), which the controller sends only while the valve is open and only on boards with pressure and dimming, the STM32 build included; no controller change is needed. With the flag, a scale that stops reporting mid-shot also hands over to the estimate. In this tree `NIGHTLY_BUILD` gates nothing but the virtual scale (six blocks in `Controller.cpp/.h`). Upstream sets it only in its nightly CI. **`env:display-headless-n16r8` sets it since 2026-12-06 (D-12, T-08):** 2,294,425 B flash, 83,124 B RAM (+812 B, +40 B over the build without it), and the binary contains the hand-over log text. Bluetooth scales pair with the headless module's own radio, so the STM32's lack of BLE does not matter (library `gaggimate/esp-arduino-ble-scales` v1.0.7). How accurate the flow estimate is on this machine is unknown.

**Source:** `src/display/core/Controller.cpp:395-399,807-813,1340-1352,1466-1522,1587-1595`, `GaggiMateController.cpp:643-654`, `peripherals/DimmedPump.cpp:49`, `Controller.h:358-368`, `process/BrewProcess.h:66-80`, `process/Process.h:4`, `platformio.ini` `lib_deps`, `.github/workflows/build-nightly.yml:57,83,103`

### L-142

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (installed source)

How the STM32 build's fault paths ended before T-04, all with every output left at its last level. (1) STM32duino FreeRTOS 10.3.3 defines `HardFault_Handler`, `BusFault_Handler` and `UsageFault_Handler` as **strong** symbols that blink `LED_BUILTIN` (`errorBlink`: `noInterrupts`, `pinMode`, `digitalWrite`, a nop delay), and the library is linked as objects (`libArchive: false`), so a second definition does not link. (2) `MemManage_Handler` and `NMI_Handler` are weak aliases of the startup file's `Default_Handler` loop; so is every unused interrupt vector (since T-15 the 32 left are aliases of the stop, L-152). (3) The PlatformIO STM32 builder defines `NDEBUG`, so the core's `Error_Handler()` and `_Error_Handler()` are inline `while (1)` macros, defined only if not defined yet; the core reaches the HAL config's optional `hal_conf_extra.h` first. The variant's `SystemClock_Config` calls `Error_Handler()` before `setup()`. (4) `FreeRTOSConfig_Default.h` sets `configASSERT` to mask interrupts and spin, and `configCHECK_FOR_STACK_OVERFLOW` and `configUSE_MALLOC_FAILED_HOOK` to 0, all three without `#ifndef`; the library reads `STM32FreeRTOSConfig.h` instead of that file when one is on the include path. (5) The heap is newlib's (`heap_useNewlib_ST.c`), whose `_sbrk` calls the malloc-failed hook when enabled. (6) The core's `_exit()`, where `abort()` ends, is a weak loop. (7) The core's port table `GPIOPort_list` is in RAM; `digitalPin[]` and `analogInputPin[]` are `const`.

**Source:** `STM32duino FreeRTOS/src/STM32FreeRTOS.c:26,113,122,131`, `library.json:13`, `src/FreeRTOSConfig.h:11-17`, `src/FreeRTOSConfig_Default.h:132,134,220`, `portable/MemMang/heap_useNewlib_ST.c:172-190`; `framework-arduinoststm32/tools/platformio/platformio-build.py:252`, `libraries/SrcWrapper/inc/stm32_def.h:262-276`, `system/STM32F4xx/stm32f4xx_hal_conf.h:7-13`, `variants/.../variant_BLACKPILL_F411CE.cpp:108,120`, `libraries/SrcWrapper/src/syscalls.c:131`, `libraries/SrcWrapper/src/stm32/PortNames.c:32`; CMSIS `startup_stm32f411xe.s:112,242-248`

### L-146

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (dry run, synthetic refusals, the PlatformIO build), UNVERIFIED (real publish, tagged build, the fork's workflow runs). **Updated by T-34 (2026-12-08, L-177):** the assets, the checks, the nightly mode, a tagged build and the fork's workflows

A fork release is published by hand with `fork/scripts/release/release_fork.sh <tag>` (T-03, 2026-12-06; steps in releasing.md section 4). It stages `display-headless-n16r8-firmware.bin` (the module's OTA asset, L-145) and `controller-stm32-blackpill-firmware.bin` (DFU only) and runs `gh release create <tag> --repo <origin's owner/repo> --verify-tag --latest`; it publishes nothing under `--dry-run`, refuses origin = `jniebuhr/gaggimate`, never overwrites a release, and a real run needs a terminal and the tag typed back. It refuses unless the tag is `v2.<minor>.<patch>`, on HEAD and on origin, the tracked tree is clean, `git describe --tags --dirty --match 'v*'` equals the tag, the display image holds the tag as a whole C string, the fork's release URL and the asset name and no `jniebuhr/gaggimate/releases`, `web_ui.bin` is more than the 1-byte stub, is older than the image and its size equals the `web_ui_blob.S.o` contribution in the link map, and the STM32 file is under 512 KiB with a Cortex-M vector table. **Dry run at HEAD `765382d`, no tag:** 5 checks fail and nothing is staged; with `--dry-run --ignore-tag-state` the rest pass (display image 3,082,416 B, controller image 153,928 B, web UI 786,236 B embedded) and the `gh` command is printed. Synthetic images were refused for an upstream URL, a non-Cortex-M controller file, a `v2.0.0-1-g...` stamp and the 1-byte stub. `--build --skip-web` ran the PlatformIO build (up to date, same sizes). **Not covered:** a real publish; a build from a tagged commit (so that the image stamps the bare tag is untested; `git describe` on a tagged clean HEAD prints the tag by definition); `--build` with the web UI step; whether a pushed `v*` tag starts upstream's `build.yml` on the fork and fails at its upload step (Actions are enabled on the fork, no runs yet; read from the files, T-16).

**Source:** `fork/scripts/release/release_fork.sh`, `releasing.md` section 4, `.github/workflows/build.yml`, `.github/actions/upload-firmware/action.yml`

### L-152

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (nm, map, vector table dump)

Unused interrupt vectors in the STM32 build (T-15, 2026-12-06). Before T-15, 32 vector-table entries resolved to the startup file's `Default_Handler` (`arm-none-eabi-nm firmware.elf`: one address shared by `Default_Handler` and 32 weak names): `DebugMon_Handler`, `WWDG`, `PVD`, `TAMP_STAMP`, `RTC_WKUP`, `FLASH`, `RCC`, `DMA1_Stream0..7`, `ADC`, `SPI1..5`, `RTC_Alarm`, `SDIO`, `DMA2_Stream0..7`, `FPU` (`_IRQHandler`). `nm` over every `.o` and `.a` of the build found no definition of any of them outside the startup object, and the STM32 core and its bundled libraries define none (grep). They are now strong aliases of `gm_unused_vector` in `stm32_failsafe.cpp:180-214`, which stops with `GM_FAULT_UNUSED_VECTOR` (12). Checked after the change: `.isr_vector` holds 102 words; none points at `Default_Handler`, whose section is in the map's discarded list; 32 point at `gm_unused_vector` (0x0800afad, Thumb bit set); the rest point at the core's EXTI, TIM, I2C, USART and OTG_FS handlers, FreeRTOS's SVC and PendSV, the core's SysTick, and the five fault handlers, as before. To repeat after adding a library: list the names at `Default_Handler`'s address with `nm` (none expected), and `nm` the build's objects for the 32 names (only `stm32_failsafe.cpp.o` expected).

**Source:** `.pio/build/controller-stm32-blackpill/firmware.elf`, `firmware.map`, `startup_stm32f411xe.s`

### L-155

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (log, SWD reads), DERIVED (crystal, 5 V rail), UNVERIFIED (thermocouple open-circuit fault: skipped by the owner; outputs off at a stop)

**First run on the owner's hardware (T-12, 2026-12-06), mains unplugged.** Flashed over the owner's ST-Link (clone, V2J29S7; Windows needed WinUSB via Zadig) with `upload_protocol = stlink`, OpenOCD `tool-openocd` 3.1200.7. **Chip, read over SWD before flashing:** DEV_ID 0x431 rev 0x1000 (STM32F411xC/E), 512 KB flash, RDP level 0 (not read-protected), no write protection. The running Gaggiuino Gen 3 had HSE on with PLLM 23, PLLN 490, PLLP 4 (about 133 MHz, overclocked; USB clock not 48 MHz, and no USB device enumerated under Gaggiuino), a setting only sensible with a 25 MHz crystal. **Boot:** `hardware verified`; MAX31855 frames steady, thermocouple 22.25 C and cold junction 24.3 to 24.8 C at room temperature, no fault bits; ADC conversion at code 0 took 7,849 to 7,856 us: ADS1015; no HX711 (scale disabled, L-140); zero-cross 0 Hz (no mains); `Initialization done` at 6.4 s; ping timeout and outputs stopped 21 s after boot (no GaggiMate display yet, error 5, by design). `S` dump: pressure 0.00 (clamped at 0, so it does not prove 0.5 V), temperature 22.25. The ADC's 5 V side answers (VDD 5 V, L-016, L-017), so the 5 V rail was powered on the bench; the board stayed up while the BlackPill's USB-C was unplugged, so the ST-Link also feeds it, and which source fed the 5 V rail is not known. **Switches:** four clean changes (on, off, on, off), no bounce; the log does not name the input. **Idle diagnostics (to 400 s):** `tasks=15`, `msp` 672 to 800, `drop=0`, ADC `conv=500 wake=1000 late=0 maxlate` 33 to 125 us, `err=0`; **1 or 2 `stall` (10 ms or more) in every boot, all before the 15 s report, none after**; `gap` 249/10/249/3/17 (as DERIVED); heap free 41.2 to 41.4 KB of 105,584 B (faults-and-watchdog.md section 10 expected 58 to 66 KB: that estimate was wrong, the margin is still wide), untouched 41.2 KB; least stack free: idle 432/512, taskwdt 624/768, postmortem 792/1024, GaggiMateS 3904/4096, ADSAdc 2000/3072, loop 6864/8192, GmDispatch 5900/6144, diag 1712/2048, esp_timer and timer 884/1024, Heater 2828, DimmedPump 2800, DigitalInp 2360 and 2384, Max31855Th 2836 (of 3072). Idle values only: R-16 sizing waits for brew, steam and link-loss paths. **Faults on purpose (T-15 builds):** `=1` reported `reset=iwdg,pin`, `stop=hardfault code=4 count=1 boots=1 upms=20135 ipsr=3`, `pc=0x0800b5fe` (in `gm_test_fault_poll()`), `exc=0xffffffed cfsr=0x00008200 hfsr=0x40000000 bfar=0x60000000`, reset about 2 s after the stop; `=2` stored `stop=task-stall code=11 task=loop ipsr=0 at=0x0800b67c` (`supervisorTask`) at `upms=22223`, reset about 1.8 s after the stop, and reported it once USB was back. The normal build was flashed again (`gm_test_fault_poll` absent). Outputs going off at the stop could not be seen: with no display the controller already holds them off and rewrites them every 250 ms (`stopOutputs()` on ping timeout); moved to T-13. **USB quirk:** after the `=2` watchdog reset Windows failed to enumerate the board through a USB hub (VID 214B, PID 7260): `Device Descriptor Request Failed`, code 43; the chip ran normally and its OTG core sat suspended with address 0. A soft disconnect (OTG `DCTL.SDIS`) and a chip reset over SWD did not recover it; replugging directly into the PC did. Most likely the hub or host; it happened once, after the second watchdog reset of the session, and every other reset (four uploads, one watchdog) re-enumerated.

**Source:** `t12-usb.log` (scratchpad, not kept), OpenOCD reads of DBGMCU, RCC, FLASH_OPTCR, RTC BKP, OTG_FS registers

### L-156

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (that fork's `include/stm32f4_pindef.h`, `platformio.ini` `[env:stm32f4]`, `ControllerConfig.h` `GM_STM32F4_V1`, `GaggiMateController.cpp`, `lib/common/src/logging.h`; this tree's `Max31855Thermocouple.cpp`, `Heater.cpp`), DERIVED (the lag, checked by `test/fork/test_thermocouple_filter`), UNVERIFIED (use on hardware; whether 460800 fails on the owner's cable and module)

**The other GaggiMate-on-BlackPill port, and upstream's thermocouple filter (T-19, 2026-12-06).** (1) `David-Huynh/gaggiuino-gaggimate`, a GitHub fork of GaggiMate (read at its `master` on 2026-12-06, 55 commits past upstream `818ca88`), builds the controller for `blackpill_f411ce` (env `stm32f4`) with the same Gaggiuino V3 pin map as `GAGGIUINO_V3_STM32`: heater PA15, pump PA1, zero-cross PA0, valve PC13, MAX31855 PA5/PA6/PB4, I2C1 PB6/PB7, buttons PC14/PC15, HX711 PB0/PB8/PB9; no SSR2. It runs J1 (USART2, PA2/PA3) at **115200 baud**, with the comment "460800 caused signal issues - keep at 115200", and raises the STM32 receive buffer to 512 B because STM32duino's 64-byte default "drops configuration batches". Its commits and comments point to use on real hardware, which its docs do not state. It is not a drop-in for this branch: its own protocol version 10016 (needs its display firmware), separate hand-kept STM32 copies inside about 15 upstream controller files, every `ESP_LOGx` compiled out on the STM32, `IWatchdog` (4 s) started after setup and fed by the loop task only, the core's default fault handlers. (2) Upstream's `Max31855Thermocouple::loop()` starts its filter at 0 and adds a fifth of each valid sample every 250 ms, so after a boot with the boiler at 93 C it reads more than 5 C low until the 14th sample (about 3.25 s), while `Heater::loop()` runs the PID on that reading as soon as a setpoint is above 0. That fork takes the first valid sample as it is; T-19 does the same in the STM32 build.

**Source:** <https://github.com/David-Huynh/gaggiuino-gaggimate>

### L-157

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (logs, SWD, esptool; module `Link down` at each restart), DERIVED (pump re-command after a reconnect: code reading), UNVERIFIED (shot history on the card; heater pin at a stop)

**Headless module and display link on the owner's hardware (T-13, 2026-12-06), mains unplugged.** **Module:** ESP32-S3 (QFN56) rev v0.2, 8 MB embedded PSRAM, 16 MB quad flash. `esptool get_security_info`: Secure Boot and Flash Encryption disabled, `SPI_BOOT_CRYPT_CNT` 0, all six key blocks USER/EMPTY, so L-134's flash-encryption warning does not apply to this module. The loader's partition table was nvs, otadata, app0 (2,560 KB), app1 (2,624 KB), `tempdata` (7,232 KB) and `webdata` (3,896 KB) flagged encrypted, and `efuse_em` (an eFuse emulation partition). **Tooling:** PlatformIO's esptool 4.9.0 imports `intelhex` at start-up and it is not installed in this PC's Python (`espefuse` also needs `cryptography`); the session used a stand-in module on `PYTHONPATH`. Install `intelhex` before flashing the module again. **Flash:** chip erase (13.3 s), then `-t upload --upload-port COM3`: bootloader at 0x0, partitions at 0x8000, boot_app0 at 0xe000, firmware 3,082,416 B at 0x10000, every hash verified. No filesystem image is needed: `LittleFS.begin(true)` formats on first mount and the web UI is embedded. The log, `ESP_LOG` included, comes out on the CH343 port (UART0, 115200), despite `ARDUINO_USB_CDC_ON_BOOT=1`. **First boot:** fresh NVS (every key NOT_FOUND), PSRAM enabled, **SD init failed** (`sdmmc_init_ocr: send_op_cond (1) returned 0x107`) with a card inserted (owner; past cabling trouble with this reader), AP `GaggiMate` with a generated 10-character password at 4.4.4.1, `Controller link on UART rx=18 tx=17 @ 460800 baud`, link up about 2.7 s after boot, `proto=16 local=16`. The 460800 baud link needed no fallback (L-156). Controller side: `Link up`, one invalid frame dropped when the module reset mid-stream, error 0 once pinged. **Web UI (owner):** live temperature and 0 bar shown, setup wizard skipped, Pressure Sensor Rating 12, Alt Relay / SSR2 None, Brew mode: controller heater setpoint 93.00, PID output 1000 of 1000, PA15 high. A brew started by the owner stayed active for minutes (valve PC13 high, pump 0) with no mains; not investigated. **Outputs off at a stop:** `GM_STM32_TEST_FAULT=1` build, the four output pins polled over SWD every 5 ms or so (2,545 samples in 45 s): the valve went 1 to 0 at the stop with its pin still an output (driven by the fail-safe, not the reset), and the pins returned to reset modes 2.0 s later; report `stop=hardfault upms=20137`. The heater was already 0 in that run (see the restart finding below), so heater-off at a stop was not observed; it is the same loop (L-143). **Link loss:** the module was held in reset through the CH343's RTS line for 35 s: controller `Link down` at once, `Ping timeout detected` 19.2 s later, heater pin 1 to 0 19.9 s after the hold began (SWD). After release the link was back in 2.4 s, error 0, setpoint 0 (the module had rebooted; its mode was not read). **Restart finding (T-20), corrected the same evening:** after a controller restart with the module in Brew mode the heater setpoint stayed 0, **because the module switches itself to Standby on every link drop** (`onConnectionChanged(false)` calls `setMode(MODE_STANDBY)`, `src/display/core/Controller.cpp:297-300`; the module logged `Link down` at each restart). Upstream's design, and safe. A first reading blamed the controller's start-up order (`_comms.init()` at `GaggiMateController.cpp:191` brings the UART link up about 1 s before the outputs and handlers are set up); that gap is real, but the module re-sends its full state 5 s after each reconnect (`STATE_SETTLE_RESEND_MS`) and its config for 8 s, which covers it. **What is wrong:** `setMode(MODE_STANDBY)` does not end a running process (`activateStandby()` would: it also calls `deactivate()`, line 1378), so a brew running at the link drop stays active in Standby, and after the reconnect `updateControl()` commands the valve open again (seen: PC13 high after two restarts) and, for a profile phase with a target, the pump, while the UI shows Standby. **Images:** controller builds flashed from 22:42 on included another session's uncommitted T-19 change (L-156); USB plugged directly into the PC re-enumerated after every reset.

**Source:** `t12-usb.log`, `t13-module.log` (scratchpad, not kept); `GaggiMateController.cpp:191-375`; `src/display/core/Controller.cpp` `updateControl()`

### L-158

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (bench, SWD, logs, disassembly)

**A link drop now ends the running process (T-20, 2026-12-06).** `src/display/core/Controller.cpp` `onConnectionChanged`: `setMode(MODE_STANDBY)` became `activateStandby()` (the same `setMode(MODE_STANDBY)` followed by `deactivate()`), the pattern `onError()` already uses from the same dispatch task (`GmDispatch`, no lock held; `Endpoint` sends take its recursive mutex briefly), so no new locking. Shared upstream display code: every display env changes, Bluetooth displays included; a shot cut off by a link drop is recorded as ended. Disassembly of `Controller.cpp.o` (`display-headless-n16r8`) shows the handler's literal pool now holding `Controller::activateStandby()`. `display-headless-n16r8` 3,081,789 B flash, 83,124 B RAM (unchanged figures). **Bench, mains unplugged:** owner started a brew in the web UI (SWD: heater PA15 and valve PC13 high); controller reset over the ST-Link (`reset run`) and the four outputs polled over SWD for 45 s (2,893 samples): all stayed off throughout. The module logged `Link down` 2 s after the reset and `Link up` 3.8 s later. Before the change the same sequence re-opened the valve about 11 s after the controller booted (L-157). Heating does not resume either: the module stays in Standby until the owner selects Brew, as upstream intends. (Only with both rockers off: a rocker left on woke it, L-194.) Not covered by a test: the simulator needs SDL2 and a macOS or Linux toolchain, and the display controller has no host unit tests. Controller stacks after the heater and switches had run (idle, link up): Heater 2032/3072, DigitalInp 1984 and 2384, GmDispatch 4724/6144, GaggiMateS 2916/4096.

**Source:** `src/display/core/Controller.cpp:297-303`, `t20-module.log` (scratchpad, not kept)

### L-159

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (owner's report), UNVERIFIED (details under load)

**The machine runs GaggiMate on mains (owner, by 2026-12-07).** After T-20 the owner closed the machine and ran it on mains with both boards as flashed (controller `c71fee2`, module with the T-20 fix): it worked fine. No controller log was taken, so heat-up, pump dimming (R-04), pressure readings and stack use under load (R-16) are not recorded; PLAN phase 6 was not run step by step. The owner deferred T-14 and T-21. The System page of the web UI shows empty display and controller versions: expected, since `scripts/auto_firmware_version.py` stamps `git describe --tags --match "v*"` and this shallow clone has no `v*` tag (releasing.md section 2).

**Source:** owner, 2026-12-07; `git describe` exits 128 here

### L-160

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (pip, the three tools run)

**esptool's Python packages installed for module work (2026-12-07, owner's yes).** PlatformIO Core 6.2.0 runs from the Microsoft Store Python 3.13 (user site-packages); there is no `~/.platformio/penv`, and `tool-esptoolpy` 4.9.0 ships without the packages its `pyproject.toml` lists. Installed there with `python -m pip install --user`: `intelhex` 2.3.0, `cryptography` 51.0.1 (with `cffi` 2.1.1, `pycparser` 3.12), `ecdsa` 0.19.2, `PyYAML` 6.0.4, `bitstring` 5.0.0 (with `tibs` 2.0.2), `reedsolo` 1.7.0, each within that file's bounds (`pyserial` was already there). Checked: `esptool.py version` prints 4.9.0 without the stand-in module L-157 used; `espsecure.py --help` loads; `espefuse.py --chip esp32s3 --virt summary` and `check_error` run to the end on a virtual chip (exit 0); `pip check` finds no broken requirements. Not yet used on the module.

**Source:** `tool-esptoolpy/pyproject.toml`; `python -m pip list --user`

### L-161

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (code, builds, host test); not run on hardware

**Controller log and console over J1 (SQ-03 stage 1, T-25, 2026-12-07), built, not run.** Why not a USB cable from the BlackPill to the module's native USB port: the ESP32-S3 would have to be a USB host, for which Arduino-ESP32 has no ready serial class, a cable would join the two boards' 5 V lines, and it still could not flash the BlackPill (ROM DFU needs BOOT0 at reset) (DERIVED). **Wire:** a third channel, `UartTransport::CHANNEL_LOG` = 2, only with `-DGM_REMOTE_LOG` (set in `env:controller-stm32-blackpill` and `env:display-headless-n16r8`); messages `SUBSCRIBE`, `TEXT` (u16 sequence, u32 lines lost, at most 240 B of whole lines) and `CONSOLE` (`lib/NanoPbComm/src/uart/UartLog.h`). A receiver without the channel drops a frame for it with one warning (`UartTransport.cpp`, `handleFrame`), and the controller sends `TEXT` only after `SUBSCRIBE`. **Controller** (`src/controller/stm32_remote_log.cpp`): `gm_log`, the diagnostics and the post-mortem reporter append every line to a 4 KB ring of whole lines under BASEPRI (`gm_remote_log_logic.h`; full ring drops the oldest lines and counts them); the server's pump task sends at most one frame per 50 ms, only while subscribed and only if `Serial2.availableForWrite()` covers the whole encoded frame (253 B of the 1,024-B buffer), because the core's `Uart::write()` spins while its buffer is full (`framework-arduinoststm32/cores/arduino/Serial.cpp:611-615`, VERIFIED, code). `CONSOLE` characters go through a 32-character queue into `handleSerialCommand` from the loop task. **Module** (`src/display/core/ControllerLog.cpp`): subscribes at link up and every 10 s, keeps 32 KB in PSRAM (`LogTextRing.h`, offsets from module boot), adds `[module]` lines for link changes, missing frames and lines the controller lost; `GET /api/controller/log[?since=N]` (headers `X-Log-Start`, `X-Log-Next`, `X-Log-Link`) and `POST /api/controller/console` (`cmd`). Bench reader `fork/scripts/bench/remote_log.py`, checked against a local stand-in server (catch-up, partial lines, an overwrite gap, a command). **Host test** `test/fork/test_remote_log`: 22 pass; 15 mutations of the three pure headers each caught (one, in the ring's drop loop, hung the test, so the loop now also stops on an empty ring). **Sizes:** STM32 158,180 B / 28,852 B (+1,112 B / +4,392 B against a clean build, 157,068 B / 24,460 B; the 4 KB ring is most of the RAM), 26 warning lines as before, none in the new code; `display-headless-n16r8` 3,085,661 B / 83,180 B (+3,836 B / +56 B against a clean build, 3,081,825 B / 83,124 B), plus 32 KB of PSRAM at run time and 16 KB for each log request while it is answered; stock `controller` 735,185 B / 61,812 B, `display-headless-8m` 3,074,109 B / 82,652 B and `display` 3,984,605 B / 97,016 B, each equal to a clean build of `e2871df` with the same version stamp (`v1.10.0-gaggifree1-1-ge2871df-dirty`; the recorded 735,153 B and 3,074,077 B had a shorter stamp).

**Source:** SQ-03 (#88); T-25

### L-163

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (source, focused tests, builds; on the machine 2026-12-07, L-167: full power after the baseline, no reset, gains saved), DERIVED (failure mechanism; the reset itself was not reproduced)

**PID autotune starved the STM32 heater-task watchdog (T-27, 2026-12-07).** The owner reported that Calibration showed Autotune in Progress but the boiler never reached the advertised full power. **Mechanism (DERIVED from source, bench still owed):** `Heater::loopAutotune()` runs the entire tune inside one call to `Heater::loop()`, but T-05 only marked `TASK_HEATER` after `loop()` returned. The default six-sample baseline deliberately holds output off for about 6 s; the heater watchdog timeout is 2 s, so the fail-safe can stop and reset the controller before the first full-power cycle. **Fix:** under `GM_PLATFORM_STM32`, `loopAutotune()` calls `gm_task_alive(TASK_HEATER)` at the start of each approximately 999 ms control cycle. Timeouts and fault stops are unchanged; a task that really stops marking is still caught. **Host verification:** new `test/fork/test_heater_autotune` directly includes the production `Heater.cpp`, `Autotune.cpp` and `SimplePID.cpp` with a fake clock/GPIO and flat sensor; it checks full power after the baseline, heartbeat gaps no greater than 1 s, and the expected timeout callback. It passes; `test_autotune_simc` (5) and `test_task_watchdog` (20) also pass, 26 focused cases. **Builds:** `controller-stm32-blackpill` 158,204 B flash / 28,852 B RAM and stock `controller` 735,185 B / 61,812 B, both SUCCESS with stamp `v1.10.0-gaggifree1-5-g20fc70d-dirty`; the stock figure matches T-25's same-length-stamp build, so the guarded code does not alter the ESP32 size. `display-headless-n16r8` also builds successfully at 3,086,333 B / 83,180 B; that working-tree image includes T-26's concurrent machine-profile changes, so the display size delta is not attributable to T-27. **Location:** `master`, immediately after `f2e3de1`; no separate worktree. **Not covered:** the controller has not been flashed with T-27 and no physical autotune has run. Bench steps and gate are in T-27 (#119).

**Source:** `lib/GaggiMateController/src/peripherals/Heater.cpp`, `fork/stm32/lib/stm32_compat/src/gm_task_watchdog{,_logic}.h`, `test/fork/test_heater_autotune/`, `platformio.ini`, `stm32-port.md`

### L-164

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (AN2606 Rev 71)

**The F411's ROM bootloader cannot be reached over J1 (SQ-02 F1, 2026-12-07).** AN2606 Rev 71, section 38, Table 84: on the STM32F411xx the system bootloader listens on USART1 (PA10/PA9) and on USART2 only on PD6/PD5, plus USB DFU; it is bootloader version V13.0 (Table 85). The 48-pin F411CE has no PD5 or PD6, and J1 is PA3/PA2 (USART2 on its other pins). So even a jump from the application into system memory lands in a bootloader the module cannot talk to, and the module cannot drive BOOT0 or NRST anyway. USB DFU (BOOT0 at reset) and SWD over the ST-Link stay the recovery paths. Updating the BlackPill through the module therefore needs a bootloader of our own (SQ-02, firmware-update.md section 13).

**Source:** SQ-02 (#87) section 8.2

### L-165

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (DS10314 Rev 8 Tables 39, 40, 45, 47 and section 3.17; PM0214 Rev 10; local sources), DERIVED (divider, alignment, sector addresses)

**Chip facts for a bootloader of our own (SQ-02 stage 0, 2026-12-07).** **Flash** at 32-bit parallelism (2.7 to 3.6 V), typical / maximum: word program 16 / 100 us; sector erase 16 KB 250 / 500 ms, 64 KB 550 / 1,100 ms, 128 KB 1 / 2 s; mass erase 4 / 8 s; at 16-bit parallelism 128 KB takes 1.3 / 2.6 s. Endurance 10 kcycles; retention 20 years at 55 C after 10 kcycles. **Clocks:** HSI 16 MHz, factory-calibrated to 1 % at 25 C but -8 % to +4.5 % from -10 to 85 C, so a 460800-baud link next to the boiler needs the 25 MHz crystal (L-139): divider 3.375, 462,963 baud, +0.47 % (DERIVED). LSI 17 / 32 / 47 kHz (min / typ / max), the independent watchdog's clock. **Backup domain:** 20 backup registers (80 B), not reset by a system reset or a power reset, supplied from VDD or VBAT. **Vector table:** 102 entries (16 system + IRQ 0 to 85, last `SPI5_IRQn` = 85); PM0214 Rev 10 section 4.4.4: the `VTOR` offset must be aligned to the number of exception entries, minimum 128 words, so 512 B here (DERIVED), which a 512 B slot header in front of the vector table keeps. **Software:** STM32duino `IWatchdog.begin()` enables LSI, writes the start key, then sets prescaler and reload, so it takes over a watchdog someone else started; `src/controller/main.cpp` calls it within milliseconds of `setup()`. The core places an image with `build.flash_offset` (both `VECT_TAB_OFFSET` and `LD_FLASH_OFFSET`) and `upload.maximum_size` (`LD_MAX_SIZE`). The module's `default_16MB.csv` has two 6.25 MB app partitions. **Not read:** RM0383 (over the 10 MB limit of the fetch tool), so the sector addresses, whether an erase stalls only flash reads, and whether a system reset stops the IWDG stay DERIVED or open; firmware-update.md 13.1 explains why the design depends on none of them.

**Source:** DS10314 and PM0214 from st.com (text extracted with `pdftotext`, not kept); `framework-arduinoststm32`: `startup_stm32f411xe.s`, `stm32f411xe.h`, `libraries/IWatchdog/src/IWatchdog.cpp`, `tools/platformio/platformio-build.py:149-160, 355`; `framework-arduinoespressif32/tools/partitions/default_16MB.csv`

### L-166

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (host parser, builds, live versions); the new stamp is not flashed yet

**Untagged builds of the fork's two envs are stamped with their commit (T-22, 2026-12-07).** `scripts/auto_firmware_version.py` keeps upstream's `git describe --tags --dirty --match "v*"`; when that prints nothing and the env sets `custom_version_fallback = commit` (only `controller-stm32-blackpill` and `display-headless-n16r8`), it stamps `v0.0.0-g` + `git describe --always --dirty --abbrev=7 --exclude "*"`, for example `v0.0.0-g45b37de-dirty` (15 characters clean, 21 dirty). **Why the `vX.Y.Z` shape:** at every boot `WebUIPlugin::setup` builds `GitHubOTA`, which parses its own version and, at `controller:ready`, the controller's, with `from_string(version.substring(1))` (`lib/OTA/src/semver_extensions.cpp`): it reads `numbers.at(1)` and `numbers.at(2)` after splitting on dots. Compiled on the host with the module's own source, `20fc70d` and `20fc70d-dirty` throw `std::out_of_range`; `v0.0.0-g20fc70d`, its `-dirty` form, a 23-character cut, the empty stamp and `v1.10.0-87-g20fc70d` parse (VERIFIED, host). On the module an uncaught throw aborts and restarts it (DERIVED), so a bare SHA would restart it at every boot. **Length:** the controller's version crosses J1 in `SystemInfo.version` (`max_size:24`, `lib/NanoPbComm/proto/gaggimate.options`, copied with `strlcpy`), so at most 23 characters reach the module. VERIFIED live on 2026-12-07: after T-27's flash at `86e934a` (built while the local tag existed) the module reported display `v1.10.0-gaggifree1-7-g86e934a` and controller `v1.10.0-gaggifree1-7-g8`. The commit stamp fits. **Stock envs:** the option is not set, so they stamp as before (empty in this clone). **Builds (2026-12-07, before the commit, so stamped `v0.0.0-g539e877-dirty`; web UI rebuilt with T-26):** `controller-stm32-blackpill` 158,196 B / 28,852 B and `display-headless-n16r8` 3,086,509 B / 83,180 B, each image holding the stamp once as a C string; stock `controller` 735,153 B / 61,812 B with an empty stamp, the baseline. All SUCCESS.

**Source:** T-22; D-14

### L-167

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (builds, flash logs, Wi-Fi log, API), DERIVED (reload undoing gains)

**Both boards flashed at `86e934a`; SQ-03 log, T-27 autotune and T-26 checked on the owner's machine (2026-12-07).** **Build** in a clean worktree, stamp `v1.10.0-gaggifree1-7-g86e934a`: `controller-stm32-blackpill` 158,204 B flash / 28,852 B RAM (no `gm_test_fault_poll`); `display-headless-n16r8` 3,086,525 B / 83,180 B with the web UI rebuilt by `scripts/build_webui.sh` (bundle 786,424 B, T-26 code present). The main checkout's bundle (786,236 B, 2026-12-06 01:07) predated T-26, so the module images built there for T-26 and T-27 did not carry T-26's web changes. In a fresh tree the first module build generated `lib/OTA/src/ca_bundle.c` after PlatformIO's project checksum, and the next `pio run` of either env wiped `.pio/build` for both; one more build of each fixed it. **Flash**, mains unplugged: BlackPill over the ST-Link (Verified OK), module over COM3 (bootloader, partitions, boot_app0, firmware 3,087,152 B, every hash verified); J1 stayed connected. **SQ-03 stage 2, off mains:** `/api/controller/log` answered with `X-Log-Link: up`, the controller's lines from its first boot line on and the boot report (`reset=software,pin`, `stop=none`); `S` through `/api/controller/console` returned the whole dump; diagnostics every 10 s with `drop=0 ldrop=0`; a reset over the ST-Link gave `[module] link down`, `link up` 4 s later and the new boot complete. Off-mains boots showed `stall=4` (0 at 10 s, 4 at 20 s, none later); the mains boot `stall=1`. Heap free 36.4 KB (41.2 KB before T-25; the 4 KB ring). **Versions:** the module reports `v1.10.0-gaggifree1-7-g86e934a`, the controller `v1.10.0-gaggifree1-7-g8`, cut by `SystemInfo.version max_size:24` (`gaggimate.options:18`). **On mains**, machine closed, no cable at the machine: boot report `reset=por,bor,pin`, `stop=none`, zero-cross 99 Hz. **T-27 autotune** from Calibration (defaults, 1360 W), started at 28.76 C raw: 12 cycles flat (baseline plus heat lag; SIMC L = 9.00 s), then a steady rise at about 1.5 C/s to 46.42 C, finished after 30 cycles (uptime 58.9 to 87.9 s). Diagnostics during the tune: heater mark gap 999 and 1000 ms (the 2 s timeout was the limit), no reset, no new boot report. Result Kp 30.0556, Ki 0.3340, Kd 138.8302, Kff 0.7353 (= 1000/1360), SIMC k' 1.4787 C/s, tau2 4.62 s; saved as `pid` `30.056,0.334,138.830,0.735` (was the profile's `58.397,1.027,249.055,0`; `steamPid` unchanged). Least free heater stack 1,780 of 3,072 B after the tune. **Heat-up with the new gains** in Brew (setpoint 101 C raw = 93 C shown, offset 8): 44.2 to 101 C in 102 s, peak 104.0 C (+3.0 C) 52 s after crossing, held there for about 50 s, then down to 102.75 C (+1.75 C) 3 minutes after crossing with the output at about 7 %; still settling when recorded. Not compared with the profile's gains. **T-26:** 1360 W reached the tune (`wattage=1360W`, Kff). The saved `machineProfileSelection` stayed the revision 1 reference (`hash` `0e634b902d8ae98b`, no `heaterWattage`): the reload was not saved. A reload would write the profile's `pid` into the form and undo the tuned gains on Save (`selectProfile()`, `profileToForm()`; DERIVED); T-28. **SQ-03 on mains:** about 10 minutes with autotune and the heat-up, no lost lines, missing frames or `Dropped ... invalid frames` on the controller side; `remote_log.py` kept reading across the module's power cycle. **Host tests:** T-27's `-I test/fork/test_heater_autotune/native_stubs` gave every suite its `Arduino.h`, breaking `test_heater_coordinator` and `test_simple_pid_rate`; that header is now empty unless `GM_TEST_HEATER_AUTOTUNE_STUBS` is defined: 17 of 17 suites (without `test_ota_loadtest`), 213 test cases pass.

**Source:** worktree `fw-update-side-quest-c3ee3f`; `controller-wifi.log` (scratchpad, not kept); `/api/settings`

### L-168

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (builds, disassembly, `slot.bin` parse, host tests; on the board: boot through the bootloader, trial and confirm, BKP18R reset cause, outputs off over SWD), DERIVED (output timing before the first SWD sample)

**SQ-02 stage 1 firmware built and host-tested (T-30, 2026-12-07), then run on the board the same day.** **Bootloader** `env:stm32-bootloader`, no framework, CMSIS registers only: 1,844 B of sector 0 (linker `Memory region` lines; PlatformIO's own size line shows 0 B because the sections have their own names), 1,544 B copied to SRAM, info words `GMBL` v1 at `0x08003FF0`. Disassembly of `.boot`: AHB1ENR GPIOA and GPIOC; GPIOA `BSRR = 0x81020000` (PA15, PA8, PA1 low) at the 10th instruction, push-pull, no pull, `MODER` output at the 22nd; GPIOC `BSRR = 0x20000000` (PC13) and output by the 34th; then IWDG `0xCCCC`, `0x5555`, `PR = 6`, `RLR = 1000`, bounded wait, `0xAAAA`; then the copy and a long call into SRAM. No load from SRAM before the copy. `startSlot()` disassembly: BKP17R (RTC + `0x94`) = 0, DBP and PWREN off, IWDG `PR = 6`, `RLR = 0xFFF`, CRC reset and clock off, SysTick off, all 8 `ICER` and `ICPR`, `VTOR`, `msr msp`, `bx`. **Slot A** `controller-stm32-blackpill-a`: 159,660 B flash / 28,852 B RAM, image 160,180 B (65 % of 245,248 B); `SystemInit()` writes `VTOR = 0x08004200` (`USER_VECT_TAB_ADDRESS`); `gm_postmortem_boot()` reads RTC + `0x98` and `0x9C` (BKP18R, BKP19R). `slot.bin` checked in Python: magic, layout 1, seq 1, size 160,180 B, slot 0, confirmed, header CRC and image CRC match, vector table SP `0x20020000`, reset handler in slot A, image info block at image offset `0x23980` with the version stamp. **Slot B** `controller-stm32-blackpill-b`: 159,668 B / 28,852 B, image 160,180 B (61 % of 261,632 B), `slot.bin` written. **Other builds**, stamp `v0.0.0-g4409523-dirty` (21 characters, the length of T-22's): `controller-stm32-blackpill` 158,196 B / 28,852 B and `display-headless-n16r8` 3,086,509 B / 83,180 B, both equal to T-22's figures (L-166), so unchanged; the module with the web UI bundle copied from the main checkout (786,424 B, the flashed one); stock `controller` 735,153 B / 61,812 B with an empty stamp, the baseline. Every STM32 controller build has the same 27 warning lines, none from the new files. The ST-Link upload commands were read with `-t envdump`, not run: slot A writes `slot.bin` at `0x08004000`, verifies it and erases sector 6; slot B writes at `0x08040000` and erases sector 1; the bootloader writes its `.bin` at `0x08000000` (16 KB, sector 0 only). **Host tests:** `test_slots_logic` 30 cases pass (29 written in the first session; one fixed, it zeroed a version word that was already zero; one added for `vectorTableFits()`); `gm_slot_header.py --selftest` gives the pinned values. Full native run (without `test_ota_loadtest`): 18 of 18 suites, 243 test cases, 0 failed. **Bench (2026-12-07, machine off mains: `Detected ZC frequency: 0Hz`; ST-Link and the module's USB on the PC, J1 connected; log over Wi-Fi):** commit `4966f5a`, stamp `v0.0.0-g4966f5a`. Bootloader flashed (`Verified OK`); with no valid slot it waited with BKP17R `BLRN`, BKP18R `0x14000000`, BKP19R its complement, PA15, PA8, PA1, PC13 outputs and low (SWD reads, core running). Slot A on trial (`GM_SLOT_TRIAL=1`): `slot A: ... seq 1, on trial, 1 boots on trial (0 failed), bootloader v1`, boot report `reset=software,pin csr=0x14000000` through BKP18R, `slot A confirmed after 60 s`; header read over SWD: `GMS1`, layout 1, seq 1, 160,164 B, confirmed `CONF`, not rejected, boot word 1 = clean, slot B header erased. Reset over the ST-Link: started as confirmed, no new boot word. Test-fault build (`-DGM_STM32_TEST_FAULT=1`, confirmed): HardFault after 20.1 s, next boot `reset=iwdg,pin csr=0x24000000`, `stop=hardfault`, `cfsr=0x00008200 hfsr=0x40000000 bfar=0x60000000`; restarted, not counted. Normal slot A, `outputs_poll.tcl` across a reset: 2,837 samples from 2 ms to 45 s, all four outputs low (machine in Standby). Left on the board: bootloader v1 and slot A, confirmed. While the bootloader waited with no slot, the module logged `link down`/`link up` every 1 to 2 s with nothing sent on J1 (cause not looked at; matters for stage 2). Bench log `t30.log` in the session scratchpad, not kept. **Not covered:** a power-on reset (no power cycle was done), and the output level in the microseconds before the bootloader's first stores (disassembly only).

**Source:** `fork/stm32/bootloader/`, `fork/scripts/build/stm32_slot_image.py`, `fork/scripts/build/stm32_bootloader_build.py`, `src/controller/stm32_slots.cpp`, `fork/stm32/lib/stm32_compat/src/gm_slots{,_logic}.h`, `test/fork/test_slots_logic/`, `platformio.ini`, firmware-update.md 13.15

### L-169

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (builds, `cmp`, byte search, `nm`, host tests), DERIVED (the flapping's cause; the DMA request mapping and flash wait states, from ST's usual F4 tables, not read in RM0383); nothing run on the board

**SQ-02 stage 2 built and host-tested (T-31, 2026-12-08); nothing flashed.** All figures with stamp `v0.0.0-g6d90292-dirty` (21 characters, as T-22's and T-30's). **Bootloader v2** `env:stm32-bootloader`: 8,100 B of sector 0's 16,368 B (49 %; linker `Memory region` lines), 7,792 B copied to SRAM, 5,760 B `.bss` (4 KB DMA ring, request, answer and frame buffers); only `Reset_Handler` and `Fault_Handler` stay in flash (`nm`), and `boot_start.cpp` is unchanged, so L-168's disassembly of the first instructions holds. The linker warns that the SRAM load segment is RWX, as it must be for code copied to SRAM. **Slot builds** `-a` and `-b`: 160,764 B flash / 29,052 B RAM each (stage 1: 159,660 / 28,852 B, so +1,104 B flash and +200 B RAM for the `INFO` answer and the hand-over); images 161,284 B, 65 % of slot A and 61 % of slot B; 27 warning lines each, none from the new files. `controller-stm32-blackpill` 158,196 B / 28,852 B, equal to T-22 and T-30 (L-166, L-168), so unchanged. **Stock `controller`** 735,153 B / 61,812 B and **byte-identical** (`cmp`: 0 bytes differ) to a clean build of `6d90292` made in the same worktree before any firmware edit. A first attempt differed in 65 bytes: the ESP32 app descriptor's SHA-256 of the ELF file (offsets 176 to 207) and the image's checksum and SHA-256 (the last 33 bytes), with every loaded byte equal. The ELF's debug information records line numbers, and new lines inside `#ifdef GM_STM32_SLOTS` above stock declarations (in `GaggiMateController.h` and `src/controller/main.cpp`) had moved them; placed at the end of the class and the file, nothing moves. **Module** `display-headless-n16r8` with both images and the web UI bundle copied from the main checkout (786,424 B, the flashed one): 3,415,205 B / 84,444 B (T-30: 3,086,509 B / 83,180 B; +322,568 B are the two images). `firmware.bin` contains `controller-a.bin` at offset `0x1b24` and `controller-b.bin` at `0x29128`, byte for byte, both carrying the module's own stamp in their image info blocks (slot 0 and slot 1). MD5s of this pair: A `4e9e02e1...`, B `fc916b90...`. **Host tests:** new suites `test_uart_ota_slots` (16: `INFO` bytes pinned, round trip, decode refusals, the application's answers equal to the refusal's for `DATA`/`END`/`ABORT`, `planUpdate()`), `test_boot_link` (9: first listen, keepalive cadence and flags, timeout, frames built as `UartTransport` builds them), `test_boot_receiver` (22: MD5 against RFC 1321's vectors, sectors and the free slot, installs into A and B with the erase points, duplicate `BEGIN`, restart, repeated chunk, the refusal at offset 0, the four `END` checks, write and erase failures, `INFO` from the bootloader, `ACTIVATE` and its refusals, a torn pair, `ABORT`). Full native run without `test_ota_loadtest`: 21 of 21 suites, 290 test cases, 0 failed. 24 deliberate mutations of the new logic, each caught by a failing test. **Checked in code:** the module's Standby sends heater setpoint 0 (`Controller::getTargetTemp()` returns 0 in `MODE_STANDBY`), so the controller's idle check (`slotEnterUpdate()`) holds in Standby. **The T-30 link flapping (L-168):** the module counts the link up only after a frame that passes COBS and CRC-16 and says the peer hears it (`UartTransport::handleFrame()`), and the stage 1 bootloader left PA2 floating, so the frames came from an undriven wire; the module's own keepalives coupling back from its TX wire is the likelier source, since noise passes the CRC once in 65,536 frames. Not measured. Stage 2 drives PA2 from the bootloader on. **Found:** PlatformIO wipes `.pio/build` of every env when the set of source file names under `src/` or `lib/` changes, which is why generated files that first appear during a build wipe it at the next run (troubleshooting.md section 8).

**Source:** `fork/stm32/bootloader/boot_update.cpp`, `boot_hw.h`, `fork/stm32/lib/boot/src/gm_boot_{link,receiver}_logic.h`, `gm_md5.h`, `gm_slots_ota.h`, `lib/NanoPbComm/src/uart/UartOtaSlots.h`, `UartOtaReceiverStm32.cpp`, `src/display/core/ControllerSlots.cpp`, `fork/scripts/build/build_controller_images.sh`, `scripts/embed_controller_images{,_pre}.py`, `test/fork/test_{uart_ota_slots,boot_link,boot_receiver}/`, firmware-update.md 13.16

### L-170

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (git history, source, host tests); nothing run on the board

**The J1 link's history upstream, and a guard for it (T-33, 2026-12-08).** Read from upstream's history up to `f2cf708` (2026-12-07): `lib/NanoPbComm/src/uart/` has four commits. `3edb73b` (2026-06-07) added the transport as a draft; `0567e99` and `1c4520f` changed no byte on the wire; `2dbdf44` (2026-11-12, in `v1.10.0`) **changed the wire format** (a channel byte in every frame, a flag byte as keepalive) and added the UART update, so an end at `v1.9.0` cannot talk to one at `v1.10.0`; nothing touched the folder after it. `SystemInfo.version` has been field 2 since `ccfe792` (2026-05-30). On the same day as the wire change upstream replaced `ble_ota_dfu` with `BleOta*` and kept the service and characteristic UUIDs and command bytes (compared in source, not run). **Before this card** a changed channel number, keepalive flag or keepalive length left `test_boot_link`, `test_boot_receiver` and `test_uart_ota_slots` all passing, because those suites test the bootloader's own copy of the rules and never compile upstream's transport. **Now** `test/fork/test_frozen_link` (6 tests) compiles upstream's `UartTransport.cpp` and compares its bytes with frames computed by a separate COBS and CRC-16 implementation. It caught 17 of 17 deliberate changes (channel number, keepalive flag, keepalive interval, link timeout, largest datagram, CRC start value, baud constant, COBS run length, CRC byte order, longer keepalive, a renumbered command, a new command, byte order of numbers, chunk size, a renumbered status, the version field's number and its size). Full native run without `test_ota_loadtest`: 22 of 22 suites, 296 test cases, 0 failed. The module's updater is the fork's `ControllerSlots`, not upstream's `UartOtaSender`, and compares MD5s, not the version field.

**Source:** `test/fork/test_frozen_link/`, firmware-update.md 13.11; `jniebuhr/gaggimate` at the commits named

### L-173

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (builds, host tests); DERIVED (behaviour on the machine, from the code)

**The controller update goes before the startup mode; the rejection note counts every crash (T-35, 2026-12-08).** Module only, behind `GM_CONTROLLER_SLOTS` (firmware-update.md 13.18). The startup mode (`Controller::onSystemInfo()`) and the auto-wakeup's Brew (`AutoWakeupPlugin`) go through `ControllerSlots::holdMode()`: while the start-up check runs, a mode other than Standby waits (`StartupModeHold.h`), and the machine stays in the Standby that `Controller::setup()` starts in (`updateControl()` sends heater setpoint 0, pump power 0, valves closed: idle for `slotEnterUpdate()`). Released by `ControllerSlots::loop()` on the Arduino loop when the check decides (up to date, rejected, no answer to `INFO`, or the first `INFO` answer from an application after `ACTIVATE` or a transfer; the follow-up asks every second until then) or 60 s after the first hold. Dropped, leaving Standby, by any other change to a mode other than Standby (the owner wins), a link loss outside the install phase, a controller error or an autotune start. `gm_uart_ota::failedTrials()` gives a crashed image its boot-word failures plus the rejecting crash, and a never-confirmed one its boots; both module notes use it. **Host tests:** new `test_startup_mode_hold` (10) and 3 in `test_uart_ota_slots`, two of them through the bootloader's own `decide()` (3 and 10); 7 deliberate mutations all caught; full run 23 of 23 suites (without `test_ota_loadtest`), 309 cases, 0 failed. **Builds** (stamp `v0.0.0-g68682c2-dirty`): `display-headless-n16r8` 3,417,517 B / 84,468 B with both slot builds (160,764 B / 29,052 B, images 161,284 B); `controller-stm32-blackpill` 158,196 B / 28,852 B; stock `controller` 735,153 B / 61,812 B, `display` 3,985,297 B / 97,016 B and `display-headless-8m` 3,074,821 B / 82,652 B, each the same size as a build of `68682c2` with the same stamp. Built at the same path, the two stock display images differ from that baseline only in the build time, the image hashes and the line numbers that Arduino-ESP32's `ESP_LOGx` passes (`__LINE__`), moved by the guarded lines in `Controller.cpp` and `AutoWakeupPlugin.cpp`; the stock `controller` differs only in the ELF hash. Built in another folder, `display-headless-8m` also reorders rodata (library build folders are named by path hash), so compare such images at one path. **Found, not changed** (T-37): every OTA request restarts the bootloader's 30 s give-up, `INFO` included, so the follow-up keeps a bootloader that waits after a refused `ACTIVATE` in update mode for its 5 minutes.

**Source:** firmware-update.md 13.18; `src/display/core/ControllerSlots.cpp`, `StartupModeHold.h`; `lib/NanoPbComm/src/uart/UartOtaSlots.h`; `fork/stm32/bootloader/boot_update.cpp` `poll()`

### L-174

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (code: channels, URLs, upstream's nightly; host test: the ordering); DERIVED (pre-release reach)

**The module's update has two channels; the nightly one is how a pre-release reaches it (2026-12-08).** The web UI's update settings pick the channel (`WebUIPlugin.cpp:50`, `:308-310`). On `latest` the module asks `<GM_OTA_RELEASE_URL>latest`, follows the redirect to the newest release's tag and downloads from `.../download/<tag>/` (`GitHubOTA.cpp:40-60`, `common.cpp:9-25`). GitHub's `releases/latest` skips pre-releases and drafts (releasing.md section 2). On `nightly` it asks `<GM_OTA_RELEASE_URL>tag/nightly`, which does not redirect, so it reads `.../download/nightly/version.txt` and downloads from `.../download/nightly/` (`GitHubOTA.cpp:61-77`). On both it updates only when that version is above its own stamp. Upstream publishes its nightly as a rolling pre-release tagged `nightly` with a `version.txt` from `git describe` (`.github/workflows/build-nightly.yml:49`, `:177-183`). So a fork build published as the `nightly` pre-release reaches a module set to the nightly channel and stays invisible to one on `latest`. **Ordering, tested on the host (T-34, 2026-12-08)** by `test/fork/test_ota_version_order`, which runs the module's own `semver_extensions.cpp` and `semver.c` unchanged and asks what `update_required()` asks (11 cases pass; three deliberate mutations of the comparison were all caught): releases order by `N` as numbers (`gaggifree10` above `gaggifree9`), and a new upstream base is above everything on the old one; a build after a tag, `v1.10.0-gaggifree1-<n>-g<sha>`, reads above that tag and below the next, and two such builds order by `<n>` as numbers whatever their hashes; `-dirty` reads above its commit and below the next; the same stamp is never offered again, so two images of one commit cannot replace each other; a nightly reads above the release it was built after, so a module switched back from the nightly to `latest` takes only the next release (going back needs USB); an untagged `v0.0.0-g<sha>` reads below every release, so the module on the machine (`v0.0.0-g8edc163`) is offered the first one, **but two untagged builds order by the text of their hashes, not by age** (a digit ranks below a letter), so a nightly must be built after one of the fork's tags (`release_fork.sh --nightly` refuses otherwise, L-177); a build after upstream's tag (`v1.10.0-87-g<sha>`) reads below every fork release; every 23-character cut of a nightly's stamp (the controller's `SystemInfo.version`, L-166) still parses. Details in releasing.md section 2.

**Source:** `lib/OTA/src/GitHubOTA.cpp`, `common.cpp`; `src/display/plugins/WebUIPlugin.cpp`; `.github/workflows/build-nightly.yml`; `test/fork/test_ota_version_order` (T-34); SQ-05

### L-175

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (CI and local runs)

**The fork's CI, and how images are compared (T-38, 2026-12-08).** `.github/workflows/fork-ci.yml` (only the fork has it) runs on pull requests and on pushes to `master`; `ci-gate` fails when any job failed or was cancelled, and a job a change does not need reports as skipped. Actions are on; upstream's `build.yml`, `build-nightly.yml` and `pr-flash.yml` are disabled in the repo's settings; CodeQL default setup covers c-cpp, python, javascript-typescript and actions. `fork/scripts/ci/compare_images.sh <base> [env...]` builds the base and the head in one folder with `GM_BUILD_VERSION=v0.0.0-gcompare` and `SOURCE_DATE_EPOCH` set to the base commit's time. ESP32 images that differ only in the ELF file's SHA-256, and the checksum and digest after it, count as identical. With a comment-only change that moved line numbers in shared headers, 9 of 9 images were identical: the stock `controller` firmware apart from that hash, every STM32 image byte for byte. **Found:** in a fresh clone `fork/scripts/build/build_controller_images.sh` lost slot A's image, because the first `pio run` creates `src/version.h` and so the second wiped `.pio/build`; it now builds both slots in one run. **At the start** (report only): clang-format would rewrite 12 of the 82 C/C++ files the fork added; 170 lines in 84 files name a private ID; cppcheck over the 54 controller-side files finds 4 high, 5 medium and 21 low; CodeQL's 6 open alerts are all in upstream's files. **CI results** (Linux): 24 of 24 native suites, 316 cases, 0 failed, `test_ota_loadtest` included; web 33 tests, 0 failed; `controller-stm32-blackpill` 158,188 B / 28,852 B, `-a` and `-b` 160,748 B / 29,052 B, `stm32-bootloader` 8,100 B of 16,368 B; the stock `controller` identical to `b13bf6c`'s.

**Source:** `.github/workflows/fork-ci.yml`; `fork/scripts/ci/`; https://github.com/pvyleta/gaggimate/pull/1

### L-177

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (dry runs, builds, `gh api`)

**Release tooling for D-17, and what a pushed tag starts on the fork (T-34, 2026-12-08).** `fork/scripts/release/release_fork.sh <tag>` publishes a release and `--nightly` the rolling `nightly` pre-release (releasing.md section 4). Assets: `display-headless-n16r8-firmware.bin`; `controller-stm32-blackpill-bootloader.bin` (ST-Link, `0x08000000`); `controller-stm32-blackpill-slot-a.bin` (header and image, made with `gm_slot_header.py` from the slot A build the module holds; ST-Link, `0x08004000`, erase sector 6); for a nightly `version.txt` with the build's stamp. The old `controller-stm32-blackpill-firmware.bin` (no bootloader) is gone. `--build` runs `scripts/build_webui.sh`, `fork/scripts/build/build_controller_images.sh`, then `pio run -e stm32-bootloader -e display-headless-n16r8`. New checks: the module image holds both slot builds byte for byte, and they are a slot A/B pair from one build, stamped like the module and not newer than it (a module built without them fails); the bootloader fits sector 0 with its reset vector there (it has no stamp, so without `--build` a warning); every workflow under `.github/workflows/` that publishes releases is disabled on the fork; a nightly's stamp is `v<X.Y.Z>-gaggifree<N>-<n>-g<sha>`, clean, after a fork tag (L-174), and needs immutable releases off; a tag push still to do is a TODO in a dry run, not a failure. The script never tags, moves a tag or pushes. **Fresh-tree bug:** in a new clone slot A's `pio run` creates `src/version.h`, so slot B's run wiped `.pio/build` and `build_controller_images.sh` stopped when it copied slot A. T-38 found the same in CI and fixed it the same day by building both slots in one `pio run` (L-175); the T-34 dry runs below ran first with a fix of their own (each image copied right after its build), then again with T-38's. **Dry runs** in a throwaway clone of `master` outside the repo, with a local tag that was never pushed and push disabled: `--dry-run --build v1.10.0-gaggifree1` (web UI, both slot builds, bootloader, module; `src/version.h` deleted first to force the wipe): every check ok, 0 warnings, the tag push as TODO; module image 3,418,144 B (3,417,517 B flash / 84,468 B RAM), slot builds 160,764 B / 29,052 B (images 161,284 B), bootloader 8,100 B of 16,368 B; the staged slot A asset is the 512 B header plus the exact image the module holds. One empty commit later, `--dry-run --build --skip-web --nightly`: every check ok, `version.txt` `v1.10.0-gaggifree1-1-g10717b6` plus a newline, the TODO `git push --force origin <sha>:refs/tags/nightly`, and `gh release create nightly --verify-tag --title "Nightly <stamp>" --prerelease --latest=false` with the four assets. Refused as designed: `--nightly` at the tagged commit itself, a dirty untagged stamp (`v0.0.0-g0678cbd-dirty`, in the session's worktree), and the module rebuilt with no slot builds (2 failures). **What a pushed tag starts (VERIFIED with `gh api`):** Actions are on; `build.yml`, `build-nightly.yml` and `pr-flash.yml` are `disabled_manually` (T-38); `check.yml` and `ota-testbench.yml` run on every push, tags included, and publish nothing; `fork-ci.yml` runs on pull requests and pushes to `master`; CodeQL default setup is configured. So a `v*` or `nightly` tag push starts two read-only runs. Enabled, `build.yml` would update the release of the pushed tag with upstream's images (`allowUpdates: true`), and `build-nightly.yml` would move `nightly` on every push to `master`. The fork holds upstream's tags (`v1.10.0` and older, `nightly` at `459b16f`) and no releases; immutable releases are off. HANDOVER ("Actions are off") and releasing.md ("expect a red Build run") were out of date. **Not covered:** a real publish, a tag push, a module updating from a release (SQ-05 stage 2).

**Source:** `fork/scripts/release/release_fork.sh`, `fork/scripts/build/build_controller_images.sh`, releasing.md section 4; T-34

### L-183

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (GitHub and SonarQube Cloud APIs, the pull requests)

**The fork's merge gate (T-39, 2026-12-08; since 2026-12-09 the check `claude-review` replaces `CodeRabbit`, D-21).** Ruleset `master merge gate` (id 29035421) on `master`: a pull request is required (squash only), with one approving review (stale approvals dismissed on push), every conversation resolved and the checks `ci-gate` (app 15368), `CodeRabbit` (347564), `SonarCloud Code Analysis` (12526) and `CodeQL` (57789) (since 2026-12-09 `claude-review` (app 15368) in place of `CodeRabbit`, D-21); no deletion or force push. Repository admins may bypass it on a pull request only (the API reports `current_user_can_bypass: pull_requests_only`), so nobody can push `master`, also not with the owner's token. The repository allows squash merges only, allows auto-merge and deletes merged branches. SonarQube Cloud: organization `pvyleta`, project `pvyleta_gaggimate`, analysis in CI, free plan (only `master` and pull requests into it), coverage left out. **Gate tests:** the docs-only PR 4 merged by itself 9 s after CodeRabbit approved it; PR 5 (a compile error) stayed blocked with auto-merge on although CodeRabbit approved it; PR 6 (one open review thread, all four checks green) stayed blocked with auto-merge on, and a plain merge was refused. A CodeRabbit approval counts (SQ-06 Q2). **Limits:** the `CodeRabbit` check is green whether or not CodeRabbit objects, so the approval and the threads are what hold a pull request; CodeRabbit does not approve a pull request that changes `reviews.auto_approvals`, and its change request blocks even with no approval required, so PR 3, which introduced the settings, was merged with the owner's admin bypass; PR 3 took 8 review rounds of about 10 minutes; CodeRabbit may approve while points outside the changed lines stand (PR 4); a pull request that cannot read `SONAR_TOKEN` stays blocked; a pull request can change `fork-ci.yml` and `.coderabbit.yaml` that judge it, which only the review instructions watch. The CodeRabbit limits held until D-21; since then the Claude review runs its script and rules from the base commit and never approves a change to them, while a pull request can still change `fork-ci.yml` and `claude-review.yml`.

**Source:** https://github.com/pvyleta/gaggimate/pull/3; `.coderabbit.yaml`; AGENTS.md (Git workflow); SQ-06 section 7

### L-184

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (code and host tests), DERIVED (the simulator's exit cause); not run on hardware

**A test build cannot be ordered or seen by upstream's update check, so the module installs it by name (T-60, 2026-12-08).** VERIFIED (code and host tests): `compare_prerelease()` in `lib/OTA/src/semver.c` reads a hash as text, so `v1.10.0-g<sha>` is above or below another test build, or a `-gaggifree` release, by accident of the hash (`test/fork/test_ota_version_order`); GitHub's `releases/latest` skips pre-releases, and the module asks for nothing else on its `latest` channel. Hence `GM_OTA_INSTALL_TAG` (`lib/OTA/src/OtaTag.h`, `test/fork/test_ota_install_tag`), `release_fork.sh --test` and `gm.py update`. Built (module, stock envs, STM32), a `--test` dry run passed every check, and the simulator refused the request in Brew and for a malformed tag and accepted it in Standby (it downloads nothing). The simulator sometimes exits with code 13; it did so with no install request at all, when a client closed its WebSocket right after connecting (2026-12-09), so this is the simulator's web server, probably an unhandled SIGPIPE (cause DERIVED). **Not run on hardware:** no test build has been published, and the module on the machine (`v1.10.0-gaggifree1`, read over Wi-Fi 2026-12-08) lacks install by tag.

### L-185

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (merge, builds, host tests), UNVERIFIED (the effect on the machine; upstream's description)

**First upstream merge by `upstream-merge.md`: `459b16f` to `27fe64d` (T-23, 2026-12-08).** No conflicts. Two one-line fixes in `GaggiMateClient`, module side: the 500 ms head start of the UART link over BLE now holds on every boot (upstream #1094: on an even millisecond the BLE connect started at once, and could then block the main loop for three 30 s timeouts), and the UART pump task runs at priority 11, above AsyncTCP's 10 (upstream #1098: a profile request could keep the pump task off the core for about a second, the controller dropped the link and the display went to Standby, also during a brew). The fork's `ControllerLog` runs in that task. `test_frozen_link` passes, as do 327 native cases (without `test_ota_loadtest`). Built: `controller-stm32-blackpill` 158,204 B / 28,852 B, `display-headless-n16r8` 3,419,581 B / 84,932 B with the slot builds and web UI. The stock `controller` is identical to `origin/master`'s; against upstream alone it has the same size and differs only in 71 constant loads (log line numbers), the ELF hash and the checksum (`fork/scripts/ci/check_upstream_stock.py`, which checks each constant against its source line). Not on the machine.

**Source:** `git log 459b16f..27fe64d`; `upstream-merge.md` section 7

### L-187

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (code, builds, host tests, image comparison); nothing run on the board

**The first whole-fork review's serious findings, checked (T-58, 2026-12-08).** Of the 22 critical and major findings T-39 listed: 16 real and fixed, 5 wrong or without effect, 1 fixed in part (the rest went away with T-60, PR 21, which removed the nightly mode); the verdicts are under T-58 (#150). **The one that matters most:** an update while the newest controller image ran on trial went into the other slot even when it held the only confirmed image, and its first `DATA` erased it; firmware-update.md 13.10 had accepted that window. Since PR 25 the module plans `Revert` in that case: `ACTIVATE` the confirmed build (no transfer), wait for its application, then send into the trial's slot. That works with bootloader v2, which is on the board. Bootloader v3 (`BL_VERSION` 3, 8,228 B of 16,368 B) refuses such a `BEGIN` with `BEGIN_FAILED`, reason 2 (`REASON_LAST_CONFIRMED`), and then leaves, as after an `ABORT`; it reaches the board only with T-54's ST-Link flash. A host test checks the module's `Revert` against the bootloader's refusal over every combination of valid, confirmed and rejected slots and their order, as the bootloader's own `INFO` reports them, with module builds that match neither slot; the application's `INFO` and a module build that matches a slot are covered by the other plan tests, not by this comparison. **Also:** the slot confirm counts only a message from the module (`lastModulePingTime`), not the reset of `lastPingTime` a reconnect makes, with the stock controller identical apart from its ELF hash; the module's start-up hold no longer releases during an install (one narrow race is left: if the 60 s limit runs out in the instant the check starts the install, `loop()` can still apply the held mode once, as every release did before; the controller's idle gate then refuses a `BEGIN` that arrives after the mode's commands; in that race a link loss right after the install starts does not bring the machine back to Standby either, since during the install a link loss keeps the held mode), yields to the owner's Standby, and goes back to Standby if a drop came between `poll()` and `setMode()`; `gm.py` hides both sides of a password change and guards `brew start`, Ctrl+C and `flush stop`; `release_fork.sh`, `compare_images.sh` and `fork/sim-stm32/run.sh` close their gaps. **Boards today** (`v1.10.0-gaggifree1`, L-180): the erase can happen only if a module carrying another controller build checks while the running image is still unconfirmed: usually its first minute (L-180 saw a confirm after 63 s), longer while the module sends no messages or the machine is busy, and for good if the trial never confirms; it has not happened on the machine. The next module release carries the guard.

**Source:** T-58 (#150); https://github.com/pvyleta/gaggimate/pull/23, /25, /26, /27, /29; firmware-update.md 13.6, 13.9, 13.10, 13.18

### L-189

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (the sim builds), DERIVED (the firmware envs)

**A new checkout's second build started over because the build itself adds source files (2026-12-09).** PlatformIO keeps a checksum of the project's configuration and of the names of the `.c/.cc/.cpp/.h/.hpp/.s/.S` files under `src/`, `include/` and `lib/` (`compute_project_checksum` in `platformio/project/helpers.py`), takes it before the build starts, and deletes the env's build folder when it differs from the last build's `project.checksum` (`clean_build_dir` in `platformio/run/helpers.py`). In a new checkout, `display-sim`'s `pre:` scripts create `src/version.h` (`auto_firmware_version.py`) and `src/display/webassets/machine_profile_schema.h` (`generate_machine_profile_schema.py`, through `sim_webui_dep.py`) after that, so the second build compiled all 291 files again (about 170 s, WSL2 on the owner's PC). `fork/scripts/sim.sh build` now creates both files first. In a new worktree with the fix: first build 291 files in 63 s (web UI bundle not rebuilt in that run), second 4 files in 22 s (the files that include `version.h`, whose build time changes), and `run --headless` answered `/api/status` on 127.0.0.1:8080. The firmware envs share both `pre:` scripts (`embed_webui_pre.py` runs the schema script), so a new worktree's second Windows build very likely starts over too (T-66).

**Source:** PlatformIO source in `~/.venvs/pio` (WSL); `fork/scripts/sim.sh`

### L-191

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (live read, fingerprints, host tests, builds, simulator and mock), DERIVED (the open points), not on the machine

**Autotuned PID gains survive a profile reload prompt and a stale settings page (T-28, 2026-12-09, `579e292`).** **Cause:** T-26's revision 2 changed the built-in profile's fingerprint, so the module's saved revision 1 reference (`0e634b902d8ae98b`, exactly upstream's definition) showed "Profile has been updated", and a reload plus Save writes the profile's `pid` over autotuned gains. Leaving `heaterWattage` out of the hash would not have been enough, because the revision is hashed too. **A second path, upstream's too:** a Settings page opened before an autotune kept the old gains and saved them back after a "Replace these machine settings?" confirm (reproduced in the simulator). **Now:** both Gaggia Classic profiles are upstream's files again (revision 1, no `heaterWattage`, which supersedes that part of L-162; the field stays supported for other profiles). A settings save sends `pid` only when the user set it (typed, from a profile or from a file). The open page and the cached settings take the autotune result, and a save that a result overlaps reads the settings again. `web/test/autotune-gains.test.js` pins both Gaggia fingerprints: if an upstream merge changes one, it fails on purpose, and the owner is told before the value is updated. **Checked:** 41 web tests; the three firmware envs built; in the simulator no reload prompt and autotune then Save kept the new gains; what a save sends was checked against a throwaway mock of the settings API. **Not on the module:** read on 2026-12-09, it still serves revision 2 (`7da72d9d1aeccebe`), and its saved reference and tuned gains are unchanged, so the prompt is still there until it gets a build with this. **Left open:** in very narrow timing around an autotune the page can show old gains or a read error, and a reload of a profile that really changed still writes that profile's gains, as upstream does.

**Source:** `web/src/pages/Settings/index.jsx`, `settingsForm.js`; `web/src/services/ApiService.js`; `web/src/data/machineProfiles/`; `web/test/autotune-gains.test.js`; pull request 31

### L-195

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (code, builds, host tests, simulator), not on the machine

**The web UI's Update is refused while a process or an autotune runs or when no update is offered, and otherwise puts the machine in Standby before the download (T-55, 2026-12-09).** Behind `-DGM_OTA_START_GATE` (`display-headless-n16r8`, `display-sim`), `WebUIPlugin::handleOTAStart()` calls `startUpdate()` for a `req:ota-start` without a `tag`, on the AsyncTCP task that handles every WebSocket request. It first reserves the update: refused if one is pending or running (`updating`, `Controller::isUpdating()`; in the fork also an install by tag and `UpdateClaim`, which the controller update at start holds), otherwise it raises `ota:update:start`. From then on `Controller::isReady()` is false, so `startProcessLocked()` and `autotune()` start nothing, and `isActive()` (under the process lock) sees every process that started before. A running process (`isActive()`: shot, flush, steam, hot water, grind), `isAutotuning()` or, after them, a request for which the last update check offered nothing ("no update is offered": `ota_start_gate::offered()` over the parts `update()` would install, against `GitHubOTA::isUpdateAvailable(true)` and `(false)`, the flags `update()` itself goes by) then refuses. The offer comes last so that the process refusal shows even when nothing is offered. Refused, the reservation is given back (`ota:update:end`, `UpdateClaim::release()`) and `evt:ota-refused` with `cp`, `rid` (the request's, if any) and `reason` goes to every client. Otherwise `Controller::onOTAUpdate()`, upstream's and until now never called, runs `activateStandby()`, and the main loop downloads as before and gives the reservation back if the update ends without a restart; the machine stays in Standby then. Brew, Steam or Water mode with nothing running goes to Standby too (the heater's target drops). The decision is `src/display/core/OtaStartGate.h`. **Every way an update starts:** the web UI's and the Android app's Update and `gm.py update --latest` send `req:ota-start` without a tag (now gated); `gm.py update <tag>` had its own gate (Standby, idle, `UpdateClaim`, unchanged); the controller update at start (`ControllerSlots::machineIdle()` and the claim, unchanged); the periodic check (`WebUIPlugin::loop()`) only checks, skips while a process runs and starts nothing. No other code writes an image (`esp_ota_begin`, `Update.begin`, `ArduinoOTA`, `ElegantOTA`: only `GitHubOTA`). Before the review's finding (PR 43) a request with nothing offered went to Standby and then ended without a restart, which `gm.py update --latest` and the Android app could cause. **Left as before:** the machine's buttons still work during the download, as on upstream, so a wake-up from Standby then is possible; the web app ignores the event, so Update during a process seems to do nothing (T-73), and `gm.py update --latest` prints it as "refused to install None". **Checked:** `test_ota_start_gate` 7 cases, and 4 deliberate mutations of the offer check and the order were all caught (3 of the first version before); `test_ota_install_tag` passes; host tests 28 of 28 suites without `test_ota_loadtest`, 363 cases, 0 failed (first version); simulator with `fork/scripts/sim.sh run --ota-offer` (new: the stand-in's update check then offers an update for both boards) 17 of 17 checks (refused during a shot, a hot water run and an autotune, with the process and the mode left alone; from Brew and from Steam with nothing running, Standby and the update's phases; the claim given back, so an install by tag in Standby is still taken; the install by tag in Brew refused as before), and with the flag off in the sim 8 of them failed (first version: the update ran during the shot and the autotune, no Standby); without `--ota-offer` 6 of 6 (a shot with nothing offered refused for the shot; idle in Brew refused with "no update is offered" and left in Brew and `ready`; the install by tag taken in Standby and refused in Brew as before). The sim's `GitHubOTA` stand-in now reports the phases of `update()`; it downloads nothing, so the restart and a real download are not covered. Builds (stamp `v1.10.0-gaggifree1-37-g64445b5-dirty`): `display-headless-n16r8` 3,095,305 B / 84,740 B without the controller slot builds, web UI 786,753 B; `controller-stm32-blackpill` 159,060 B / 28,868 B and stock `controller` 735,185 B / 61,812 B, both as before. With the offer check (stamp `v1.10.0-gaggifree1-43-ga4dc8df-dirty`): `display-headless-n16r8` 3,095,385 B / 84,740 B, stock `controller` 735,185 B / 61,812 B. `fork/scripts/ci/compare_images.sh origin/master controller display-headless-8m`: the stock `controller` images are identical; the stock `display-headless-8m` firmware differs in 69 bytes, all of them the ELF SHA-256 in the app description (0xB0), the image's appended checksum and SHA-256, and four `__LINE__` constants of unchanged log calls in `WebUIPlugin.cpp` that moved down 6 and 65 lines (base lines 287, 292, 1197, 1213). Not on the machine.

**Source:** T-55; `src/display/plugins/WebUIPlugin.cpp` (`startUpdate`, `loop`); `src/display/core/OtaStartGate.h`; `src/display/core/Controller.cpp` (`onOTAUpdate`, `isReady`, `startProcessLocked`); `test/fork/test_ota_start_gate`

### L-197

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (host tests, builds, image comparison, BlackPill sim); DERIVED (behaviour on the machine, from the code); not on the machine

**The module's follow-up no longer keeps a waiting bootloader in update mode (T-37, 2026-12-09).** Module only, behind `GM_CONTROLLER_SLOTS` (firmware-update.md 13.18). **Cause:** the bootloader restarts its 30 s give-up at every request on the OTA channel, `INFO` included (`poll()` in `boot_update.cpp`), and the follow-up asked `INFO` every second for 5 minutes, so after a failed install step that left it waiting (a refused `ACTIVATE`, a `BEGIN` with no answer or refused for its size) the machine stayed stopped in the bootloader, outputs off, for about 5.5 minutes instead of 30 s. **Now:** `gm_uart_ota::followUpStep()` (`UartOtaSlots.h`) decides per `INFO` answer: an application: ask again; the bootloader with a slot it can start (valid, not rejected), first time: `ABORT`, which it answers OK and leaves 100 ms later, and the next boot's `decide()` starts the newest valid slot, the one the give-up would have started; otherwise no `INFO` for 40 s at a time, longer than the give-up even on the HSI fallback. `ABORT` was chosen over silence alone because it ends the stop within about a second and needs no assumption about the give-up time; the receiver's `ABORT` path is the same in bootloader v2 on the board (`7c487d7`), it erases and writes nothing, and after an install or an activation it changes nothing. A bootloader with no slot to start gets no `ABORT` (it would reset into the same wait). The start check does not use the step and still sends to a bootloader with no valid slot (13.17). Not changed: a refused `ACTIVATE` in the switch back before a transfer (`revert()`) ends the check with no follow-up, and that bootloader leaves after its 30 s, as before. **Host tests:** 5 new cases in `test_uart_ota_slots` (the step; against the bootloader's own `decide()` for all 256 combinations of valid, confirmed, rejected and boots used in both slots, every wait that a reset ends by starting a slot gets the `ABORT`; the start check still sends with no valid slot) and 4 in `test_boot_receiver` (the step against the real receiver: refused `ACTIVATE` (`REASON_NO_ACTIVATION_LEFT`) then `ABORT` leaves with nothing erased or written and the old slot starts; a cut transfer; an `ABORT` after an install keeps the new slot; no `ABORT` with no valid slot); full run 27 of 27 suites (without `test_ota_loadtest`), 366 cases, 0 failed; `test_frozen_link` passes. **BlackPill sim** (`fork/sim-stm32/tests/followup.robot`, `j1.py` in the module's place, real bootloader): after a refused `ACTIVATE`, `INFO` every second kept the update mode 40 s, and the `ABORT` ended it about 0.1 s later (reset at 40.14 s), slot A started; one `INFO` at 10 s and then silence: reset at 40.01 s, 30 s after it; with no valid slot an `ABORT` reset into the update mode again. **Builds** (stamp `v1.10.0-gaggifree1-37-g64445b5-dirty`): `display-headless-n16r8` 3,426,541 B / 84,940 B with both slot builds (161,660 B / 29,068 B, images 162,180 B); `controller-stm32-blackpill` 159,060 B / 28,868 B; stock `controller` 735,185 B / 61,812 B. `fork/scripts/ci/compare_images.sh` against `2d8da60`: all 9 images identical (stock `controller`, `controller-stm32-blackpill`, `-a`, `-b` and `stm32-bootloader`).

**Source:** firmware-update.md 13.9 and 13.18; `src/display/core/ControllerSlots.cpp` `followUp()`; `lib/NanoPbComm/src/uart/UartOtaSlots.h`; `fork/stm32/lib/stm32_compat/src/gm_boot_receiver_logic.h`; `fork/sim-stm32/tests/followup.robot`

### L-210

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (code, host tests, builds, image comparison, BlackPill sim); DERIVED (behaviour on the machine, from the code); not on the machine

**A controller update the BlackPill refuses is tried again when it can succeed, and not at every start (T-76, 2026-12-09).** Module only, behind `GM_CONTROLLER_SLOTS` (firmware-update.md 13.9, 13.10, 13.18); no change to the bootloader, the slot builds or the `INFO` layout. Finding A4 of the review of 2026-12-09, confirmed in the code. **Busy:** the application answers `BEGIN` and `ACTIVATE` with `BAD_STATE`, `REASON_BUSY` while a pump power, the valve or a heater setpoint is on (`slotEnterUpdate()`); with a protocol mismatch the module sends nothing and counts the machine as idle, so after a web UI update in Brew the controller refused at once and was idle after its link-loss stop, but the module had given up until its next start. That stop trips once `(now - lastPingTime) / 1000 > 20` in whole seconds, so 21 to 21.25 s after the last ping or the link coming up, up to 23 s on the HSI fallback; it calls `Heater::stop()`, which sets the setpoint to 0, so the controller is idle from then on. Now the module plans and tries again 5, 10, 20, 30, 30 and 30 s after each refusal (`gm_uart_ota::busyRetryDelayMs()`), waiting for Standby first where it can see the machine and for J1 to be up (the stop mutes the link 2 s), and gives up for that start after about two minutes. `REASON_BUSY` and the bootloader's `REASON_TRANSFER_RUNNING` to `ACTIVATE` share the value 1; `refusalOf()` counts busy only after an `INFO` answered by the application. **No activation left:** the receiver answers `REASON_NO_ACTIVATION_LEFT` without leaving its update mode (`after_` stays `Stay`), so a `BEGIN` sent at once reaches it; a full transfer erases the slot's header sector with its first chunk and `END` writes a new header with sequence number max + 1, which frees all 8 activation pairs. The module now sends the build into that slot at once, unless the other slot runs a trial (then the spent slot is the only confirmed build: v3 refuses the `BEGIN` with `REASON_LAST_CONFIRMED`, v2 would erase it), and keeps the spent slot in its preferences (namespace `ctrlslots`: slot, sequence number and MD5 as `INFO` reported them, and whether the transfer failed). A slot's sequence number in `INFO` is `effectiveSeq()`; with all pairs used no activation can change it, and an install raises it, so "same slot, valid, same sequence number and MD5" means the pairs are still used up. Later starts skip that `ACTIVATE`: they send if the other slot holds a confirmed build, wait while it runs a trial, and do nothing once a transfer failed with the slot unchanged, until the module carries another controller build for it or the slot is written. **Host tests:** 7 new cases in `test_uart_ota_slots` (the refusal's classification; the schedule and that it covers the stop by four tries; the record; the step, and against `gm_slots::lastConfirmed()`: in every one of 128 slot-state combinations whose plan is `ACTIVATE`, the fallback sends exactly where the bootloader would take it) and 2 in `test_boot_receiver` (the fallback against the real receiver: refused `ACTIVATE`, the same build into slot A without a reset, all 16 activation words erased, sequence number 21, the record forgotten at the next `INFO`, an `ACTIVATE` taken again once the copy is confirmed; with slot B on trial the module sends nothing and the receiver refuses the `BEGIN`, nothing erased); full run 27 of 27 suites (without `test_ota_loadtest`), 375 cases, 0 failed; `test_frozen_link` passes. **BlackPill sim** (`fork/sim-stm32/tests/refusals.robot`, real controller and bootloader, `j1.py` in the module's place, `module.py` heating to 93 C and then silent): `BEGIN` refused as busy 1, 6 and 16 s after the pings stopped, the link-loss stop 21.06 s after, the fourth try at 36 s sent the application into the bootloader, which answered the retransmitted `BEGIN` OK; with slot A's 8 pairs filled, `ACTIVATE` A was refused with reason 6, the bootloader still answered `INFO` as the bootloader with free slot B and took a `BEGIN` at once. The sim has only the slot A image, so the transfer into the spent slot itself is checked only on the receiver. `followup.robot` and `dma.robot` still pass with the new `j1_activate`. **Builds** (stamp `v1.10.0-gaggifree1-41-g88b9c33-dirty`): `display-headless-n16r8` 2,638,337 B / 84,972 B with both slot builds (161,660 B / 29,068 B, images 162,180 B), without the web UI bundle; `controller-stm32-blackpill` 159,060 B / 28,868 B; stock `controller` 735,185 B / 61,812 B. `fork/scripts/ci/compare_images.sh` against `a10ad3e` (T-37's head): all 9 images identical. Local CodeRabbit review: 0 findings.

**Source:** firmware-update.md 13.9, 13.10 and 13.18; T-76 (#168); `src/display/core/ControllerSlots.cpp`; `lib/NanoPbComm/src/uart/UartOtaSlots.h`; `fork/sim-stm32/tests/refusals.robot`

### L-T79-1

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (code, host tests, builds); DERIVED (behaviour on the machine, from the code); not on the machine

**A switch back before a transfer that fails other than as busy is now followed up, so a bootloader that refused it is
sent `ABORT` and starts the trial again at once (T-79, 2026-12-09).** Module only, behind `GM_CONTROLLER_SLOTS`
(firmware-update.md 13.9 step 4, 13.18); no change to the bootloader, the slot builds or the `INFO` layout. Found in T-76. When
the current build runs on trial and the free slot holds the only confirmed build, `ControllerSlots::revert()` sends
`ACTIVATE` for the free slot. The application resets into the bootloader without an answer, and the bootloader answers the
retransmit; on a refusal such as `REASON_NO_ACTIVATION_LEFT` it stays in update mode (`after_` stays `Stay` in
`gm_boot_receiver_logic.h`). `run()` then returned with no follow-up, so the machine stood stopped until the bootloader's
30 s give-up, and every later start did the same until the trial had confirmed itself (60 s with the module's pings, so
never with a protocol mismatch) or had used its boots. Now every outcome of the switch back other than success and busy
goes to `followUp()` on the trial's slot (`gm_uart_ota::followUpSlot()`): T-37's step sends `ABORT` once to a bootloader
that holds a slot it can start, and the follow-up then asks the trial until it confirms itself, which lets the next start
send. The same covers no answer to `ACTIVATE`, another slot running after the switch, and no application within 5 minutes.
The refused slot is not kept as a `SpentSlot`: `keepSpent()` keeps a record only while the slot holds the module's own build
for it, and a switch-back target holds another build, so the record would be dropped at the next `INFO`. Each later start
while the trial is unconfirmed costs the idle controller a restart of a few seconds instead of 30 s. **Host tests:**
`test_uart_ota_slots` gains 2 cases (the follow-up's slot for each plan; the case on the module's helpers: the plan, the
refusal, `ABORT` to the waiting bootloader, `Ask` once the trial runs, and a `Send` into the old slot once the trial has
confirmed itself); `test_boot_receiver` gains 1 against the bootloader's real receiver (refused `ACTIVATE`, the receiver
still waiting, the follow-up's step `ABORT`, nothing erased or written, and `decide()` at the reset starting the trial,
the slot the follow-up watches). A mutation that follows up the refused slot instead fails all three. Not in the BlackPill
sim, which has no module side; `followup.robot` already shows the real bootloader leaving at once on an `ABORT` after a
refused `ACTIVATE`.

**Source:** `src/display/core/ControllerSlots.cpp` (`run()`, `revert()`, `followUp()`);
`lib/NanoPbComm/src/uart/UartOtaSlots.h` (`followUpSlot()`, `followUpStep()`); firmware-update.md 13.9 and 13.18; T-76 (#168)
and T-79.

### L-T83-1

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (host test), not run on the machine

**The boiler's over-temperature and read-error cut-off trips at its documented limits in a host test of upstream's own
`Max31855Thermocouple::loop()` (T-83, 2026-12-09).** `test/fork/test_thermocouple_cutoff` compiles the unchanged `.cpp` with
`GM_PLATFORM_STM32` against a scripted MAX31855. It trips (calls the error callback, which on the controller is
`thermalRunawayShutdown()`) on the pass after the 10th failed read among the last 20, and not after 9; a valid read of
0 C or below counts as failed; a failure leaves the window 20 reads later; a filtered temperature of 170.5 C trips on the
next pass, a steady 170 C does not; one raw sample of 200 C after 160 C is filtered to 168 C and does not trip, a second
one does. The trip holds: every later pass calls the callback again and reads nothing, so only a restart clears it. The
tripping pass reads nothing either, so the stop comes up to 250 ms after the reading that caused it. After a trip on read
errors `read()` is 0; after a trip on temperature it keeps the high value (the error state checks only the count and a
reading of 0 C or below), so the heater's stop rests on the callback and its latch alone. Deliberate mutations of the
limits (10 to 11 errors; 170 to 171 C; `>` to `>=` and `>=` to `>`), of the window's eviction and of the 0 C test each
fail the suite. What stays unproven: the chip's own fault bits on this board, and the stop on mains.

**Source:** `test/fork/test_thermocouple_cutoff/`, `lib/GaggiMateController/src/peripherals/Max31855Thermocouple.cpp`,
`TemperatureSensor.h` (`MAX_SAFE_TEMP`); the sim test of the same stop: `fork/sim-stm32/tests/safety.robot` (T-86, L-T86-1)

### L-T83-2

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (code, host tests, builds, BlackPill sim); not on the machine

**The task watchdog also watches the two tasks that read the brew and steam switches, so a dead one stops the machine
within about 2 s instead of leaving its rocker without effect (T-83 part 2, 2026-12-09).** Every STM32 build, no flag,
`GM_PLATFORM_STM32` in upstream's files. Before, the five watched tasks were loop, heater, thermocouple, ADC and pump;
the `DigitalInput::loopTask` of each rocker (priority 1, a pass every 100 ms, `INPUT_CHECK_INTERVAL_MS`) was not, so if
one died or hung, that rocker could no longer stop a shot or leave Steam mode, while the web UI's stop and the profile's end
still worked. Now `task_watchdog::TASK_BREW_SWITCH` (5) and `TASK_STEAM_SWITCH` (6) follow the five, with 2000 ms each
(the loop's; a dead switch task leaves no output on), one slot each so that one dead task is caught while the other runs.
`DigitalInput::watchAs()` names the slot (an atomic, since the task already runs), `GaggiMateController::watchSwitchTasks()`
sets it for `brewBtn` and `steamBtn` on the loop task right after `setup()` and before the loop's first mark, and
`loopTask` marks after each pass; an input that is not set marks nothing. Nothing was added above a log call in upstream's
`.cpp` files: the stock build's `ESP_LOGx` calls carry `__LINE__`, so a line there would change the stock image (the
local review caught it in a first version); the new member is at the end of `GaggiMateController.cpp`, the include in
`DigitalInput.h`. The post-mortem names them
`brew` and `steam`, and the diagnostics' `gap` record lists them and wraps onto a second line when it outgrows 108
characters. New entries go before `TASK_COUNT`, so the numbers 0 to 4 in older records keep their meaning. It can only add
a reason to stop: a switch task starved for 2 s by higher-priority tasks now stops the machine, as the thermocouple task at
the same priority already did. Test-fault builds gain kind 9: the loop task suspends the brew switch's task through the
handle that `gm_task_alive()` keeps in `gm_test_fault_marking_task[]` (test-fault builds only). **Host tests:**
`test_task_watchdog` with the two tasks in the good boot and two new cases (each switch task dead while the other runs,
caught within its timeout and one check; the switch timeouts no longer than the loop's), all earlier cases with seven
tasks; `test_postmortem_logic` checks the two labels. **BlackPill sim** (`safety.robot`, "A Stalled Switch Task Trips The
Task Watchdog"): with the heater at full power, the valve open and the pump at half power, kind 9 from 10 s of uptime; the
stop came at 12,122 ms of uptime, turned the heater off and closed the valve at that moment, the pump's gate stayed low
from then on, the watchdog reset the chip, the record read task-stall with task 5, and the next boot reported `task=brew`
over J1. The whole suite (14 files, 47 tests, `--jobs 8`) passes with the two new watched tasks; the full native run
(without `test_ota_loadtest`) passes 500 cases, and a switch timeout mutated to 3 s fails one. **Not reached:** the machine; a real rocker's task dying.

**Source:** `fork/stm32/lib/stm32_compat/src/gm_task_watchdog_logic.h`, `gm_task_watchdog.h`, `gm_postmortem_logic.h`;
`lib/GaggiMateController/src/peripherals/DigitalInput.{h,cpp}`; `lib/GaggiMateController/src/GaggiMateController.cpp`;
`src/controller/stm32_diag.cpp`, `stm32_postmortem.cpp`; `fork/sim-stm32/tests/safety.robot`; T-83 (#174).

### L-T87-1

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (three CI runs and two runs on the owner's PC)

**The BlackPill sim's Robot tests run in CI, on GitHub's `ubuntu-latest`, in 11 to 14 minutes (T-87, 2026-12-09).**
`fork/scripts/sim.sh stm32 setup|build|test` now runs on plain Linux: the images are built there with that machine's
PlatformIO (`~/.venvs/pio` where `sim.sh setup` made it, else `python3 -m platformio`), which stamps `v0.0.0-g<sha>` from
the runner's git. A checkout on the Windows disk still builds on Windows through Git Bash.

**CI** (job `stm32-sim`, `--jobs 4`): Renode 1.17.1 set up in 11 s from the download, 12 s from the cache; the two
images and the test-fault slot A image built in 55 to 70 s from the `stm32` job's cached toolchain. The first run, before
`safety.robot` came in: 10 files, 34 tests, all passing, job 9 min 50 s. On the merge with `master` (11 files, 38 tests):
a deliberately broken `boot.robot` (it waited for a log line the controller does not print) failed `stm32-sim` and
`ci-gate`, and the build logs and Robot results were uploaded (job 13 min 52 s); with it reverted, all 38 passed (job
11 min, tests 9 min 12 s). Seconds per file in that green run, four at once: `models` 13, `dma` 15, `reset_flags` 19,
`flash` 57, `boot` 87, `clocks` 106, `refusals` 141, `followup` 217, `safety` 262, `plant` 443, `fault_traps` 469; in the
failing run the same files took up to 30 % longer, as runners differ in speed. The suites wait in virtual time, so a
slower runner makes them slower, not wrong. `fault_traps` and `plant` alone set the floor near 8 minutes.

**Owner's PC** (WSL2, 16 threads): `boot` and `fault_traps` with the Windows build passed, so the WSL path still works;
the full suite with `--jobs 8` passed in 436 s (10 files) and ran in 513 s after the merge (11 files, the broken `boot`
failing as in CI), against about 20 minutes one file at a time.

**Source:** `.github/workflows/fork-ci.yml` (job `stm32-sim`), `fork/scripts/sim.sh`, `fork/scripts/ci/changes.sh`;
https://github.com/pvyleta/gaggimate/pull/59 (Fork CI runs 48317915942, 48322073801, 48325471139)
