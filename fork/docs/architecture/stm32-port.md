# The STM32 port: GaggiMate's controller on the BlackPill

This doc describes how GaggiMate's controller firmware runs on the STM32F411 BlackPill in the Gaggiuino PCB v3's socket:
what the port is, how it is built, what it adds for safety, and what is still unproven. It is for a developer joining
the fork who will change, build or review the controller side. Updating the BlackPill through the module, the fault
records and diagnostics, and the log over J1 have docs of their own: [firmware-update.md](firmware-update.md),
[faults-and-watchdog.md](faults-and-watchdog.md) and [remote-log.md](remote-log.md).

## 1. What the port is

### 1.1 Purpose and status

The fork's goal is a drop-in software swap: the board, the BlackPill and the cables stay as they are, and only the
firmware changes ([ADR 11](../adr/0011-goal-a-drop-in-software-swap.md)). Upstream GaggiMate runs its controller on an
ESP32-S3. The port builds the same controller sources for the STM32F411 with a thin layer of shims, so the control code
(heater PID, pressure controller, pump, thermocouple, safety logic, protocol) stays upstream's (L-137). The display
firmware runs on an ESP32-S3 module wired to J1 and talks to the controller over that UART only
([overview.md](overview.md)).

The port has run on the owner's Gaggia Classic, on mains and in daily use, since 2026-12-07 (owner's report, L-159). It
was first flashed and booted on 2026-12-06 with the machine unplugged from mains (BENCH, L-155), and talked to the
module over J1 the same day (BENCH, L-157). Which build both boards run now is in [the docs' README](../README.md). Much
of the run-time behaviour has been seen only off mains, in the BlackPill simulator or in host tests, and not measured
under load (section 7).

Statements in this doc about code were read from the source on 2026-12-10 (VERIFIED). Statements about behaviour on the
chip carry their own status.

### 1.2 The envs

The envs are in `fork/platformio.ini`, which the project's `platformio.ini` reads through `extra_configs`.

| Env | What it builds |
|---|---|
| `controller-stm32-blackpill` | The controller, linked at the start of flash, with no bootloader. It refuses every update over J1. Used as a build check, and to take a board back to having no bootloader: flashing it overwrites sector 0 |
| `controller-stm32-blackpill-a`, `-b` | The same firmware with `GM_STM32_SLOTS`, linked for slot A (image at `0x08004200`, at most 245,248 B) or slot B (`0x08040200`, at most 261,632 B) behind the bootloader. The module carries both and installs them over J1; the board runs one of them |
| `controller-stm32-blackpill-faulttest`, `-faulttest-a` | The first two with faults on purpose added (`fork/stm32/test_fault/`, `GM_STM32_TEST_FAULT`), for the bench and the BlackPill sim ([faults-and-watchdog.md](faults-and-watchdog.md) section 9.3). Never in daily use; the module's images and the releases leave them out |
| `stm32-bootloader` | The fork's bootloader in flash sector 0 (16 KB): no framework, CMSIS registers only |

The slot envs extend `controller-stm32-blackpill` and add only the slot flags, the link address and a post-build script
that writes the slot header (`fork/scripts/build/stm32_slot_image.py`). The bootloader, the slots and the update over J1
are described in [firmware-update.md](firmware-update.md).

### 1.3 What is left out or stubbed

| Feature | State on the STM32 |
|---|---|
| BLE link | None: the F411 has no radio (`GM_NO_BLE`). A stand-in transport is never up (`NoBleServerTransport.h`), so the display must be wired to J1 (USART2, PA2/PA3) |
| Controller update | The running application never writes its own flash for an update and has no `Update` class. The env without slots refuses every request; the slot builds hand the update to the bootloader (section 6.6) |
| Persistent settings | RAM only (section 6.7). The controller stores one blob, and only for dual-boiler machines, so the V3 never writes it |
| Add-on port, gear pump, LED controller, ToF | Probing compiled out (`GaggiMateController.cpp`, under `GM_PLATFORM_STM32`); SensorLib is not built. The drivers are never started |
| HX711 scale | Compiles. Its read loop (a critical section of about 100 µs, 24 clocks) is unreviewed on this core. The owner has no scale, and boot detection disables it (L-140). Keep its pins: PB0, PB8, PB9 |
| Status LEDs | `analogWrite()` behind the LEDC calls (`esp_compat.cpp`); the V3 config has no LED pins |
| Logging | USB CDC on the BlackPill's USB-C (section 5), and over J1 to the module ([remote-log.md](remote-log.md)) |

## 2. How it is built

### 2.1 Four libraries outside `lib/`

The port's own code is four PlatformIO libraries in `fork/stm32/lib/`, which only the STM32 envs add
(`lib_extra_dirs = fork/stm32/lib`):

- `compat` (`stm32_compat`): the shims that let upstream's ESP-IDF and Arduino-ESP32 code build on the STM32duino core
  (section 2.2). Force-included into the project's own sources (section 2.4).
- `runtime` (`stm32_runtime`): the controller's own code on the STM32 (section 2.3).
- `boot` (`stm32_boot`): the pure slot, link and update logic that the bootloader, the slot builds and the host tests
  share ([firmware-update.md](firmware-update.md)).
- `board` (`stm32_board`): the V3 board's fixed config and the list of its four outputs (section 2.5).

They live outside `lib/` on purpose. PlatformIO's library finder offers every library in `lib/` to every env, and the
shim's `freertos/*.h` would then shadow ESP-IDF's headers in every ESP32 env and break them.

Each library's headers reach the code that includes them by one route:

- `compat` and `runtime`: `-I` in the env's `build_flags`, which puts them on every builder's path, the Arduino core's
  included. The core reads `hal_conf_extra.h` from `compat`, which includes the runtime's `gm_failsafe.h`, and the
  FreeRTOS library reads `STM32FreeRTOSConfig.h` from `compat`; neither is a library that PlatformIO's library finder
  gives our headers to.
- `board`, `boot`, `gm_hooks` and `gm_j1`: `lib_deps`. The library finder (`chain+`) gives a library the headers of the
  libraries its sources include.
- The STM32duino FreeRTOS library's headers, which the force-included `esp_compat.h` pulls in where the library finder
  cannot see it: `stm32_sources.py` adds them to the sources it prepares (section 2.4), from the library's own builder,
  so no `.pio/libdeps` path is written anywhere.

The slot envs share `[stm32_slot]` in `fork/platformio.ini` and differ only in the slot.

Files named `*_logic.h` (with their `*_logic.cpp`) are pure: no FreeRTOS and no Arduino. The host tests in
`test/fork/test_*` compile them on the PC (`python -m platformio test -e native`).

Outside the four libraries the port has the controller's main and the code behind its hooks in `fork/stm32/app/`, built
in place of `src/controller/`: `main.cpp` (start-up, section 3.1), `gm_controller_hooks.cpp` (section 2.5) and
`stm32_image_info.cpp` (a slot image's info block with the version stamp, slot builds only). The faulttest envs add
`fork/stm32/test_fault/gm_test_fault.cpp`. It also has the build script
`fork/scripts/build/stm32_sources.py` (section 2.4) and the hooks in upstream's libraries (section 2.5).

### 2.2 The compat shim (`fork/stm32/lib/compat/src/`)

| File | Purpose |
|---|---|
| `esp_compat.h` | Force-included. `ESP_LOGE`, `ESP_LOGW`, `ESP_LOGI` call `gm_log()`; `ESP_LOGD` and `ESP_LOGV` compile to nothing, as in the ESP32 builds (`CORE_DEBUG_LEVEL=3`). `xTaskCreate` and `xTaskCreatePinnedToCore` take ESP-IDF's stack sizes in bytes and convert them to words (`configMINIMAL_STACK_SIZE` is redefined as 768 bytes), and enter each task in the diagnostics' list. `xTaskDelayUntil` for FreeRTOS before 10.4. `portMUX_TYPE` and `portENTER_CRITICAL(&mux)` map to the kernel's critical section (BASEPRI); the mux is only type-checked. An `int`-mode `attachInterrupt()`. `Wire1`, which the core does not declare, as a `GmTwoWire` with `begin(sda, scl, clockHz)`. `Serial1`, the sources' default port for the display link, as `Serial2`. The LEDC calls over `analogWrite()`. `ESP.restart()` as `NVIC_SystemReset()`. `heap_caps_*` from the FreeRTOS heap figures; the "largest free block" is all the free heap, so the status dump's fragmentation reads 0 %. The `gm_log_burst_*` calls (section 5) |
| `esp_compat.cpp` | The `ESP` and `Wire1` objects and the LEDC calls; a `yield()` that sleeps one tick (section 3.1); a `_write()` that discards stdout (section 5) |
| `esp_log.h`, `freertos/FreeRTOS.h`, `freertos/queue.h`, `freertos/semphr.h`, `freertos/task.h` | Include `esp_compat.h`, so that upstream's include lines resolve |
| `esp_timer.h`, `esp_timer.cpp`, `gm_esp_timer_logic.h` | `esp_timer_get_time()` as a 64-bit clock, and one-shot timers on a hardware timer plus a service task, task dispatch only (section 6.1); the slots' bookkeeping is host-tested (`test_esp_timer_logic`) |
| `gm_mutex.h` | `gm::Mutex`, a FreeRTOS mutex that `std::lock_guard` takes (section 8) |
| `Preferences.h` | RAM-only stand-in for NVS; a write logs that it is gone at the next reset (section 6.7) |
| `NoBleServerTransport.h` | Stands in for `BleServerTransport`: the same calls, a link that is never up, so `LinkSelector` always carries the UART session |
| `ExtensionIOXL9555.hpp` | The XL9555 address constants only, which `GaggiMateController.cpp` names for the gear pump probe; SensorLib is not built |
| `hal_conf_extra.h` | Read by the core's HAL configuration: turns `Error_Handler()` and `_Error_Handler()` into calls to the fail-safe stop (section 4.2). Stops the build with `#error` if `NDEBUG` is not defined |
| `STM32FreeRTOSConfig.h` | Read by STM32duino FreeRTOS in place of its default config: the defaults, plus `configASSERT` into the fail-safe stop, stack-overflow check 2, the malloc-failed hook, and `traceTASK_SWITCHED_IN()` moving the MPU stack guard to the task that runs next; in the faulttest envs, `xTaskGetHandle()` |

### 2.3 The runtime library (`fork/stm32/lib/runtime/src/`)

| Files | Purpose |
|---|---|
| `gm_tasks.h` | The one table of the stack sizes and priorities of the tasks the fork creates, and how they are created |
| `gm_backup.h` | Write access to the backup domain (the RTC backup registers) |
| `gm_failsafe.h`, `gm_failsafe.cpp` | The fail-safe stop and every handler that ends in it (section 4.2) |
| `gm_task_watchdog.h`, `.cpp`, `gm_task_watchdog_logic.h`, `.cpp` | The task watchdog (section 4.3); host test `test_task_watchdog` |
| `gm_usb_log.h`, `.cpp`, `gm_usb_log_logic.h`, `gm_log_backlog_logic.h` | `gm_log()`, the one non-blocking way to the USB port, and the backlog for long dumps (section 5); host tests `test_usb_log_logic`, `test_log_backlog` |
| `gm_remote_log.h`, `.cpp`, `gm_remote_log_logic.h` | The log and console over J1, with `GM_REMOTE_LOG` ([remote-log.md](remote-log.md)) |
| `gm_diag.h`, `.cpp`, `gm_diag_logic.h` | The bring-up diagnostics, with `GM_STM32_DIAG` ([faults-and-watchdog.md](faults-and-watchdog.md)) |
| `gm_postmortem.h`, `.cpp`, `gm_postmortem_logic.h`, `.cpp` | Why the last stop happened, kept in the RTC backup registers, and the reset cause, reported at the next boot ([faults-and-watchdog.md](faults-and-watchdog.md)) |
| `gm_fault_traps.h`, `.cpp`, `gm_fault_traps_logic.h`, `.cpp` | MPU regions, the divide-by-zero trap and the stack guards ([faults-and-watchdog.md](faults-and-watchdog.md)) |
| `gm_zero_cross.h`, `.cpp`, `gm_zero_cross_logic.h` | The pump gate's zero-cross watchdog (section 4.5) |
| `gm_i2c_recovery_logic.h`, `.cpp`, `gm_pressure_guard.h`, `.cpp`, `gm_pressure_guard_logic.h` | Freeing a stuck I2C bus and the stale-pressure guard (sections 4.5 and 6.2) |
| `gm_slots.h`, `gm_slots.cpp`, `gm_slots_confirm_logic.h` | The slot builds' side of an update: `INFO`, the trial's confirmation, the hand-over to the bootloader ([firmware-update.md](firmware-update.md)); host test `test_slots_confirm` for when a trial may confirm itself |
| `LatchHold.h` | The latch hold's errors, outputs and decision, and the zero-cross fault's compare-and-set (section 4.5); host test `test_latch_hold` |
| `HeaterRiseGuard.h` | The heater-rise check (section 4.5); host test `test_heater_rise_guard` |
| `ThermocoupleFilter.h` | The STM32 build's thermocouple filter step (section 6.5) |

### 2.4 Source selection: `stm32_sources.py`

A `pre:` script of the controller env (`fork/scripts/build/stm32_sources.py`) does five things. The rules for one
library (the dropped files, the renamed handlers, PSM, `boot`) name it by its `library.json` name, not a path, so they
hold wherever PlatformIO puts it. The repository's own sources are picked by place: inside the project, outside `.pio`.
A library of this repository that PlatformIO copies into `.pio/libdeps` (upstream's `NayrodPID`, a `file://` dependency
of `GaggiMateController`) is a copy, and is not prepared:

1. It leaves out the translation units that have no use on the STM32 or do not compile there: NanoPbComm's BLE
   transports (`src/ble/*`), the display-side client (`GaggiMateClient.cpp`), the UART OTA sender, and the full UART OTA
   receiver (`UartOtaReceiver.cpp`), whose place `UartOtaReceiverStm32.cpp` takes (section 6.6).
2. It force-includes `esp_compat.h` into the C++ sources of this repository (`fork/stm32/app/`, upstream's libraries
   in `lib/`, the fork's in `fork/lib/` and the port's) and of the PSM library (section 6.4), and adds the FreeRTOS
   headers that `esp_compat.h` includes to those sources' path. Not into the Arduino core or other third-party
   libraries, and not into the `boot` library, which is pure and builds the same in the bootloader.
3. It renames the STM32duino FreeRTOS library's `HardFault_Handler`, `BusFault_Handler` and `UsageFault_Handler`, so
   that the fail-safe's handlers are the ones linked (section 4.2).
4. After the link it fails the build if a vector still points at the startup file's `Default_Handler` loop, which
   means the fail-safe's list of unused vectors misses one.
5. After the link it fails the build unless `Reset_Handler`'s first call is `__wrap_SystemInit()`, which drives the
   outputs off.

The env also leaves out NimBLE-Arduino and SensorLib (`lib_ignore`).

### 2.5 The board's files and the hooks in upstream's code

The fork's files for the STM32 controller:

| File | Purpose |
|---|---|
| `fork/stm32/lib/board/src/GaggiuinoV3Board.h` | `GAGGIUINO_V3_STM32`: the V3 pin map as STM32duino pin names, which are the V3 net names ([gaggiuino-v3-board.md](../hardware/gaggiuino-v3-board.md)). Upstream's `ControllerConfig.h` includes it under `GAGGIUINO_V3`; without `-DGM_PLATFORM_STM32` it stops with an `#error` |
| `fork/stm32/lib/board/src/GaggiuinoV3Outputs.h` | Heater (PA15), SSR2 (PA8), pump (PA1) and valve (PC13) with their on levels, as compile-time constants in flash: the one list that the config, `setup()` and the fail-safe use |
| `fork/stm32/app/main.cpp` | The STM32 start-up (section 3.1). It stands in for upstream's `src/controller/main.cpp`, so an addition there has to be carried over |
| `fork/lib/gm_hooks/src/GmControllerHooks.h`, `fork/stm32/app/gm_controller_hooks.cpp` | What the fork adds around `GaggiMateController`, which names `GmControllerHooks` its friend: `setupDone()` (section 4.3); `loopPass()`, with the remote console, the latch hold, `checkPressureReading()` and `zeroCrossShutdown()` (section 4.5) and the slot confirmation; `enterUpdate()` |
| `fork/lib/gm_hooks/src/GmTaskMarks.h` | The task watchdog marks of upstream's task loops, nothing outside the STM32 build |
| `fork/lib/gm_hooks/src/GmUartPort.h` | The two steps of the J1 port's set-up that the two cores do differently |
| `fork/lib/gm_j1/src/UartOtaReceiverStm32.cpp` | The controller's side of updates over J1 (section 6.6) |

The J1 formats both boards share are in `fork/lib/gm_j1/src/` too: `UartOtaRefusal.h` and `UartOtaSlots.h/.cpp`
(section 6.6), and `UartLog.h` ([remote-log.md](remote-log.md)).

Edits in upstream's files:

| File | Change |
|---|---|
| `GaggiMateController.cpp`, `.h` | The fixed board config in `detectBoard()`; add-on probing compiled out; the calls to `GmControllerHooks` after the J1 UART's set-up, on each message from the module and around the `S` dump; `friend class GmControllerHooks` |
| `GaggiMateServer.cpp`, `.h` | The stand-in BLE transport (`GM_NO_BLE`); the serial set-up and the receive callback through `GmUartPort.h` (the STM32 has no callback, so the server's pump task polls every 15 ms); a hook for the remote log |
| `Heater.cpp`, `Max31855Thermocouple.cpp`, `ADSAdc.cpp`, `DimmedPump.cpp`, `DigitalInput.h`, `.cpp` | Each task marks itself alive for the task watchdog (section 4.3) |
| `Max31855Thermocouple.h`, `.cpp` | The filter starts from the first valid sample (section 6.5) |
| `ADSAdc.h`, `.cpp`, `PressureSensor.h`, `.cpp`, `DimmedPump.h`, `.cpp` | The I2C recovery and the stale-pressure guard (sections 4.5 and 6.2); `DimmedPump` holds a `zero_cross::WatchedPsm` (section 6.4); `ADSAdc` counts for the diagnostics (`GM_STM32_DIAG`) and has the ADS1015 option (`GM_ADC_ADS1015`, [ADR 7](../adr/0007-patch-adsadc-for-the-ads1015-behind.md)) |
| `ADSAdc.h`, `HardwareScale.h`, `Max31855Thermocouple.h`, `NtcThermistor.h` | `[[noreturn]]` on the first declaration of a task function that is defined `[[noreturn]]`. Unguarded: GCC 12 needs it, and it is valid on the ESP toolchain too |

**The stock binary stays identical.** The stock `controller` image must stay byte-identical to the pull request's base
(AGENTS.md, hard rule 3; CI compares the images, and `fork/scripts/ci/compare_images.sh` does it locally). A guarded
change can still move a stock image: Arduino-ESP32's `ESP_LOGx` passes `__LINE__`, and the ELF's debug line information
feeds a hash in the image. So a guarded addition in an upstream `.cpp` goes after the file's last compiled log call or
at its end, new members go last in the class, and includes go into the header (`Max31855Thermocouple.h`, `ADSAdc.h`,
`DigitalInput.h`). `GAGGIUINO_V3_STM32` must stay inside `#ifdef GAGGIUINO_V3`, because a namespace-scope `const`
holding a `std::string` is constructed at boot even when unused.

### 2.6 Build settings of the controller env

| Setting | Why |
|---|---|
| `platform = ststm32@20.1.0`, `platformio/toolchain-gccarmnoneeabi@~1.120301.0` | The platform's default GCC 7.2 is too old for the controller's C++17; this is GCC 12.3.1. `-std=gnu++17`, `-Os` |
| `board = blackpill_f411ce` | STM32duino's WeAct BlackPill variant (section 3.3) |
| `-DGAGGIUINO_V3`, `-DGM_PLATFORM_STM32`, `-DGM_NO_BLE` | The board config, every STM32-only change, the stand-in BLE transport |
| `-DGM_ADC_ADS1015` | The 12-bit ADS1015 the V3 was designed around. If the marking on U4 reads ADS1115, drop it: the wrong chip setting breaks the conversion timing |
| `-DPIO_FRAMEWORK_ARDUINO_ENABLE_CDC`, `-DUSBCON`, `-DHAL_PCD_MODULE_ENABLED` | USB CDC on the BlackPill's USB-C, for the log |
| `-DUSBD_VID=0x0483`, `-DUSBD_PID=0x5740` | ST's own IDs for a virtual COM port, the core's default, written out. The fork owns no USB IDs; ST's drivers take the pair as a plain serial port, and `stm32_log.py` finds the port by it |
| `-DCDC_TRANSMIT_QUEUE_BUFFER_PACKET_NUMBER=4` | 255 usable bytes instead of 127, so the longest log line fits (section 5) |
| `-DUSB_MANUFACTURER_STRING`, `-DUSB_PRODUCT_STRING` | "GaggiMate" and "GaggiMate STM32 controller". The core reads these two and ignores `USB_MANUFACTURER` and `USB_PRODUCT`; without them the host sees "STMicroelectronics" and "BLACKPILL_F411CE CDC in FS Mode" |
| `-DHWSERIAL_NONE`, `-DENABLE_HWSERIAL2` | Core 3 instantiates only the serial ports a build asks for; USART2 is the J1 link |
| `-DSERIAL_RX_BUFFER_SIZE=4096`, `-DSERIAL_TX_BUFFER_SIZE=1024` | The J1 buffers (section 6.3) |
| `-DLED_BUILTIN=PB1` | The core's fault handlers and a failed `configASSERT` blink `LED_BUILTIN`, which defaults to PC13, the valve SSR on this board. PB1 is spare on the V3 |
| `-Wl,-u,_printf_float` | newlib-nano otherwise prints nothing for `%f`, which would blank every float in the log. Costs about 10 KB of flash |
| `-DGM_STM32_DIAG` | The bring-up diagnostics ([faults-and-watchdog.md](faults-and-watchdog.md)). Remove it to build without them |
| `-DGM_REMOTE_LOG` | The log and console over J1 ([remote-log.md](remote-log.md)); `display-headless-n16r8` sets it too |
| `-DGM_HEATER_RISE_GUARD`, `-DGM_HEATER_RISE_TRIP` | The heater-rise check (section 4.5): the first calls it from the loop task, the second lets it stop the heater; the guard alone logs that the check is off. The latch hold is built without them |
| `-DGM_STM32_SLOTS`, `-DGM_STM32_SLOT=0` or `1`, `-DUSER_VECT_TAB_ADDRESS`, `board_build.flash_offset` | Slot envs only. The compiled core's `SystemInit()` writes `VTOR = FLASH_BASE | VECT_TAB_OFFSET` (the offset from `board_build.flash_offset`) whether or not `USER_VECT_TAB_ADDRESS` is set; the flag only matters to the CMSIS template |
| `-DGM_STM32_TEST_FAULT` | The faulttest envs only: faults on purpose. `GM_STM32_TEST_FAULT_KIND`, `_DELAY_MS` and `_EVERY_BOOT` tune them for one build through `PLATFORMIO_BUILD_FLAGS` ([faults-and-watchdog.md](faults-and-watchdog.md) section 9.3) |

## 3. Start-up, clocks and memory

### 3.1 Start-up

STM32duino does not run `loop()` as a task, and on Cortex-M a kernel critical section entered before the scheduler runs
leaves interrupts masked for good. So `setup()` in `fork/stm32/app/main.cpp` does only this, in order:

1. Drives heater, SSR2, pump and valve to their off level and makes them outputs (section 4.1).
2. `gm_postmortem_boot()`: takes and clears the reset flags and the last stop's record before anything can stop again.
3. `gm_fault_traps_enable()`: null pointers, division by zero, code in RAM and stack overflows fault from here on.
4. `Serial.begin()`: USB CDC.
5. Creates the loop task `loop` with the 8 KB stack that the Arduino-ESP32 loop task has, at priority 1.
6. `gm_task_watchdog_start()`: starts `IWatchdog` and the supervisor task (section 4.3).
7. `gm_postmortem_start()` and, with `GM_STM32_DIAG`, `gm_diag_start()`: two tasks at idle priority.
8. `vTaskStartScheduler()`.

The loop task runs `controller.setup()`, then `GmControllerHooks::setupDone()`, then for ever: `controller.loop()` and
`GmControllerHooks::loopPass()`. A pass handles the remote console's commands, then the latch hold (`holdLatch()`),
`checkHeaterRise()` (with `GM_HEATER_RISE_GUARD`), `checkPressureReading()`, the loop task's watchdog mark,
`zeroCrossShutdown()` if the zero-cross watchdog has a fault, `gm_slots_poll()` in slot builds, and
`gm_log_burst_send()`. Arduino's `loop()` is never reached.

STM32duino's `delay()` loops on an empty weak `yield()`, so inside a task it would burn the CPU for the whole wait. The
controller waits 250 ms per loop pass in `delay()`. `esp_compat.cpp` therefore overrides `yield()` to sleep one tick
when it is called from a task with the scheduler running, which makes `delay()` a sleeping wait, as on Arduino-ESP32.
From an interrupt or before the scheduler runs it stays a no-op.

### 3.2 Board selection

The V3 has no GaggiMate ID divider, so `detectBoard()` takes `GAGGIUINO_V3_STM32` directly and logs it
([ADR 8](../adr/0008-skip-board-detection-in-the-gaggiuino.md)). Nothing checks the hardware first
([ADR 30](../adr/0030-remove-the-boot-time-hardware-check.md)): a dead sensor or ADC is caught by the run-time stops
(section 4).

### 3.3 Clocks

`board = blackpill_f411ce` takes STM32duino's variant for the WeAct BlackPill: STM32F411CEU6, 512 KB flash, 128 KB RAM
and a **25 MHz crystal** (PLLM 25, PLLN 192, PLLP 2, PLLQ 4: 96 MHz system clock and 48 MHz for USB, DERIVED), unless
the build defines `ARDUINO_BLACKPILL_F411CE_8M` (an 8 MHz crystal: PLLM 4, PLLN 100). VERIFIED in the installed core
(`variant_BLACKPILL_F411CE.cpp`, `SystemClock_Config()`). A BlackPill with another chip or crystal would run at wrong
clocks, with USB and the UART's baud rate off, or not fit (R-18). The owner's board matches: an STM32F411xC/E read over
SWD, whose Gaggiuino firmware ran it from a PLL setting that only makes sense with a 25 MHz crystal, and USB enumerates
(BENCH, L-155; R-18 is closed; L-139). The bootloader assumes the same crystal (`HSE_HZ` in
`fork/stm32/bootloader/boot_update.cpp`).

The FreeRTOS tick is 1 kHz (`gm_task_watchdog.cpp` checks `configTICK_RATE_HZ`) and comes from the crystal. The
independent watchdog runs from the LSI clock, 17 to 47 kHz ([firmware-update.md](firmware-update.md), chip facts).

### 3.4 RAM, stacks and heap

- **Main stack.** The variant's linker script reserves `_Min_Stack_Size = 0x400` (1 KB) at the top of RAM as the main
  stack, which serves every interrupt, the USB stack's included, with FPU frames. Its lowest 32 B are an MPU guard, so
  an overflow faults instead of running into the heap ([faults-and-watchdog.md](faults-and-watchdog.md), fault traps).
- **Heap.** The heap is newlib's (`heap_useNewlib_ST.c` in STM32duino FreeRTOS) and grows up to the main stack. FreeRTOS
  takes task stacks, TCBs and queues from it. A failed allocation stops the controller (section 4.2).
- **Task stacks** keep upstream's ESP byte sizes; the shim converts them to words at the call, so
  `configMINIMAL_STACK_SIZE * 4` is 3 KB. In the V3 config: `loop` 8 KB; the heater, thermocouple, ADC and pump tasks
  and the two switch tasks 3 KB each; the server's pump task `GaggiMateServer` 4 KB; the dispatch task `GmDispatch` 6
  KB; `esp_timer` 1 KB; the task watchdog's supervisor 768 B; `postmortem` 1 KB and `diag` 2 KB at idle priority;
  FreeRTOS's idle and timer tasks; and the HX711 task, 4.5 KB, only if a scale answers. Each task gives 48 to 72 B of
  its stack to FreeRTOS's check bytes, alignment and the MPU guard. Cortex-M frames are smaller than the ESP32's, so
  these stacks are very likely larger than needed (DERIVED). The fork's own tasks have their sizes and priorities in
  `gm_tasks.h`; upstream's are sized where they are created. The diagnostics report each task's least free stack
  (`stk`); sizing waits for readings through brew, steam and link-loss paths (R-16).

## 4. Safety paths on the BlackPill

The board switches mains and a boiler heater. The paths below are the controller's protection; none of them may be
weakened (AGENTS.md, hard rule 1). The hazards are in [the hazard log](../safety/hazard-log.md).

### 4.1 Outputs off from reset

After a reset the STM32's pins float until firmware sets them, and PA15 (heater) is JTDI with a pull-up. With the
bootloader flashed, it drives the four outputs low as push-pull outputs within its first instructions after every reset
([firmware-update.md](firmware-update.md), R-07). Every controller image does it again in the first call of its own
`Reset_Handler`: the build links that call, `SystemInit()`, to `__wrap_SystemInit()` (`-Wl,--wrap=SystemInit`), which
runs the core's `SystemInit()` and then the fail-safe's `driveOutputsOff()` (`fork/stm32/lib/runtime/src/gm_failsafe.cpp`),
before `.data`, `.bss`, the constructors and the clocks. So `controller-stm32-blackpill` flashed alone leaves the pins
floating for microseconds too, not until `setup()`. `setup()` drives them off a third time.

The board's pull-downs hold the heater, SSR2 and the valve off while the pins float, the valve only on a BlackPill
without an LED on PC13; the pump's PA1 has none, but a floating input cannot light the optotriac. With a red, yellow or
green LED there, the floating valve pin can reach the valve stage's threshold, and any BlackPill may have one, so the
firmware is built for that case ([ADR 36](../adr/0036-blackpills-are-assumed-the-less-favourable-variant.md); the numbers in
[the board](../hardware/gaggiuino-v3-board.md) section 4.3; H-04 in the
[hazard log](../safety/hazard-log.md#h-04-loads-switch-on-at-power-up-or-reset-before-the-firmware-runs)). What is left is
the time the chip spends in reset or in the ROM bootloader, which only cable flashing, done unplugged, makes long.

### 4.2 The fail-safe stop

Every fault path on the STM32 ends in `gm_failsafe_stop()` (`fork/stm32/lib/runtime/src/gm_failsafe.cpp`): the fault
exceptions and NMI, the 32 interrupt vectors that nothing handles, the core's `Error_Handler()`, a failed
`configASSERT`, a stack overflow, a failed allocation, `abort()`, and the task watchdog. It masks interrupts, drives
heater, SSR2, pump and valve off through the GPIO registers from the constants in `GaggiuinoV3Outputs.h`, records why it
stopped, and spins without reloading the watchdog, so the chip resets and boots with the outputs off. It replaces the
STM32 core's and the FreeRTOS library's own fault paths, which blink `LED_BUILTIN` (by default PC13, the valve SSR) or
spin with every output at its last level; detail in
[faults-and-watchdog.md, "The fail-safe stop"](faults-and-watchdog.md#2-the-fail-safe-stop).

### 4.3 The task watchdog

Seven control tasks (loop, heater, thermocouple, ADC, pump, and the brew and steam switch tasks, T-83, L-T83-2) mark
themselves alive as they run, and a supervisor task at the highest priority checks the marks every 100 ms and reloads
the hardware watchdog (`IWatchdog`, 2 s nominal, 1.4 to 3.8 s) only while all of them are fresh. A mark older than its
task's timeout (1 or 2 s; 15 s for start-up) calls the fail-safe stop, and the hardware watchdog then resets the chip.
The timeouts rest on pass lengths read from the code, so an upstream change to the timing of `Heater`, `DimmedPump`,
`ADSAdc` or `Max31855Thermocouple` must be checked against them; the tasks, their timeouts and the deliberate
consequences are in [faults-and-watchdog.md, "The task watchdog"](faults-and-watchdog.md#3-the-task-watchdog).

### 4.4 The boiler temperature cut-offs

The cut-offs are upstream's `Max31855Thermocouple::loop()`, which the thermocouple task runs every 250 ms. Its error
callback on the controller is `thermalRunawayShutdown()`, which stops heater, pump, valve and SSR2 and latches error 4
(`ERROR_CODE_RUNAWAY`). The code calls both cut-offs "thermal runaway"; neither sees a sensor that still reads only part
of the heat. Their limits are defined in
[faults-and-watchdog.md section 1](faults-and-watchdog.md#1-the-stops-at-a-glance). A host test compiles the
unchanged `.cpp` with `GM_PLATFORM_STM32` against a scripted MAX31855 (`test/fork/test_thermocouple_cutoff`; VERIFIED,
host test, T-83, L-T83-1) and pins this behaviour:

- **Read errors.** The callback runs on the pass after the failed read that reaches `MAX31855_MAX_ERRORS` within the
  window of `MAX31855_ERROR_WINDOW` reads, not one failed read earlier. A failure leaves the window that many reads
  later.
- **Over-temperature.** A filtered temperature above `MAX_SAFE_TEMP` trips on the next pass; a steady reading at the
  limit does not. One raw sample of 200 C after 160 C is filtered to 168 C and does not trip; a second one does.
- **Latching.** The trip holds: every later pass calls the callback again and reads nothing, so only a restart clears
  it. The tripping pass reads nothing either, so the stop comes up to 250 ms after the reading that caused it. After a
  trip on read errors `read()` is 0; after a trip on temperature it keeps the high value, because the error state checks
  only the count and a reading of 0 C or below. The heater's stop therefore rests on the callback and its latch alone.

Deliberate mutations of the limits, of the window's eviction and of the 0 C test each fail the suite. The BlackPill
sim's `runaway.robot` tests the same stop end to end (an open thermocouple, a boiler past the limit). Not proven: the
MAX31855's own fault bits on this board, and the stop on mains.

### 4.5 The other protective stops

- **Link loss.** Upstream's `GaggiMateController::loop()` calls `handlePingTimeout()` once more than
  `PING_TIMEOUT_SECONDS` whole seconds have passed since the last ping from the module, at the loop task's next pass
  (limit and timing: [faults-and-watchdog.md section 1](faults-and-watchdog.md#1-the-stops-at-a-glance)). It runs
  `stopOutputs()`: the heater stops (setpoint 0), pump power 0, valve closed, SSR2 off; and error 5
  (`ERROR_CODE_TIMEOUT`), unless a thermal fault is already latched. On the bench, with the module held in reset, the
  heater pin went low 19.9 s after the hold began (BENCH, 2026-12-06, L-157).
- **Stale pressure** (T-72, every STM32 build). A pressure reading with no sample for 100 ms is stale: the controller
  reports 0 bar, and a pump with a pressure or flow target is held off without updating the pressure controller; power
  commands run on. Stale for over 1 s while the pump regulates on pressure: every output stops and error 66
  (`ERROR_CODE_PRESSURE_SENSOR`, fork-only) goes to the module, which ends the process. One second of samples without a
  gap clears it. `gm_pressure_guard_logic.h`, `gm_pressure_guard.cpp`, `GmControllerHooks::checkPressureReading()`;
  host test `test_pressure_guard`, BlackPill sim `pressure.robot`. The I2C recovery that goes with it is in section 6.2.
- **The pump gate's zero-cross watchdog** (T-71, every STM32 build). PSM switches the triac's gate low only at the next
  zero-cross edge, which may never come. So each edge restarts a watchdog, and the FreeRTOS tick hook drives PA1 low
  through its GPIO register once an edge has been seen and none came for `EDGE_TIMEOUT_MS` (the limit:
  [faults-and-watchdog.md section 1](faults-and-watchdog.md#1-the-stops-at-a-glance)). The fault latches until a
  restart and reaches the module as error 64 (`ERROR_CODE_ZERO_CROSS`) through `zeroCrossShutdown()` on the loop task.
  `DimmedPump` also cuts the gate at once on `setPower(0)`. Detail in [faults-and-watchdog.md](faults-and-watchdog.md).
- **The heater-rise check** (T-77; off from 2026-12-09, [ADR 26](../adr/0026-the-heater-rise-check-is-off.md), on
  again since 2026-12-12, [ADR 43](../adr/0043-the-heater-rise-check-is-on.md)) stops a heater that runs at 80 % or more
  with the pump off while the boiler's reading below 95 C does not rise 3 C within the window (10 to 45 s, from the
  autotune's step response, which the module sends with the heater gains; without one 35 s for the profiles of
  [ADR 44](../adr/0044-machine-profiles-bring-a-heater-rise-window.md), otherwise 45 s): every output off, error 65
  until a restart (`heaterRiseShutdown()`). The env
  sets `GM_HEATER_RISE_GUARD` and `GM_HEATER_RISE_TRIP`; the guard alone logs that the check is off. The latch hold is in
  every STM32 build: while a temperature shutdown, the zero-cross fault, the heater-rise trip or the pressure sensor error stands,
  `holdLatch()` stops again any output that a racing command switched back on. Do not turn the check off or remove its
  flags without the owner. Detail in
  [faults-and-watchdog.md](faults-and-watchdog.md).

### 4.6 What the stops cannot do

- **Hold the outputs off through a reset.** After the watchdog resets the chip, the outputs are off again only once the
  bootloader or, without it, the image's own `__wrap_SystemInit()` drives them, both within microseconds (section 4.1). If the fault repeats, the
  controller restarts in a loop with the outputs off most of the time; the post-mortem report then shows `count` above 1
  ([faults-and-watchdog.md](faults-and-watchdog.md)).
- **See a stalled supervisor at once.** If the supervisor itself stops, the outputs stay as they were until `IWatchdog`
  resets the chip, 1.4 to 3.8 s after its last reload (section 4.3).

## 5. Logging and the USB port

`ESP_LOGE`, `ESP_LOGW` and `ESP_LOGI` call `gm_log()` (`gm_usb_log.cpp`), which writes to USB CDC on the BlackPill's
USB-C. USART2 belongs to the J1 link. **No task ever waits for the USB host.**

- **One way to the port.** Every write to the USB port, from `gm_log` and from the diagnostics, goes through
  `gm_usb_try_write()`. In one critical section (BASEPRI raised up to the kernel's ceiling for a few microseconds; the
  formatting stays outside) it checks `Serial.dtr()`, true only while a terminal has the port open, and that
  `Serial.availableForWrite()` covers the whole line with its CR and LF, and then writes it. With no host it does
  nothing; with no room it drops the line and counts it (`gm_log_dropped()`, the `ldrop` field of the diagnostics).
  Rules in `gm_usb_log_logic.h`, host test `test/fork/test_usb_log_logic`.
- **Why.** The core's `USBSerial::write()` spins while the transmit queue is full and the port is open, so a long line
  held its task for milliseconds and a terminal that had the port open but did not read held it until the task watchdog
  stopped the controller (L-149). The core also assumes one writer: one critical section per line keeps two tasks from
  interleaving bytes or corrupting the queue's write index. `if (!Serial)` is not used to look for a host, because
  `USBSerial::operator bool()` sleeps 10 ms.
- **Line and queue sizes.** A log line is at most 192 bytes. The transmit queue is raised to 4 packets of 64 B (255
  usable bytes, 128 B more RAM) so that the longest line with CR and LF fits an empty queue; a `static_assert` in
  `gm_usb_log.cpp` keeps the two in step. A burst of lines faster than the host drains (64 bytes per millisecond at
  most) is cut off after the first 255 bytes.
- **Long dumps.** The `S` command's status dump (26 lines in the V3 config, up to about 1.4 KB) would mostly be dropped.
  So `GaggiMateController::handleSerialCommand()` wraps it in `gm_log_burst_begin()` and `gm_log_burst_end()`: in
  between, the loop task's lines go, fully formatted, into a 2,048-byte backlog (`gm_log_backlog_logic.h`, host test
  `test_log_backlog`). After every pass the loop task calls `gm_log_burst_send()`, which queues whole lines until one
  does not fit, so the dump takes about 7 to 9 passes of 250 ms and the loop's mark is not delayed. Until the backlog is
  empty the loop task's other lines queue behind it, so their order holds; other tasks' lines go straight to the port
  and may appear between dump lines. If the terminal closes, the rest is discarded; a line that does not fit the backlog
  is dropped and counted. One task at a time.
- **stdout.** Nothing in the controller prints to stdout. The shim's `_write()` discards, so the core's version, a
  blocking write to the debug UART that could disturb the J1 link, is not linked.
- **The port's name.** VID `0x0483`, PID `0x5740`, manufacturer "GaggiMate", product "GaggiMate STM32 controller"
  (section 2.6). Windows may keep showing an older name for a port it has already seen until the device entry is
  refreshed (UNVERIFIED).
- **Other readers.** With `GM_REMOTE_LOG` every line also goes into a 4 KB ring that the module reads over J1 and serves
  on Wi-Fi ([remote-log.md](remote-log.md)); `gm_log` then formats every line, USB host or not. With `GM_STM32_DIAG` a
  low-priority task adds a few lines every 10 s ([faults-and-watchdog.md](faults-and-watchdog.md)).

## 6. Peripherals and the J1 link on the STM32 core

### 6.1 `esp_timer` and the ADC schedule

`ADSAdc` schedules its conversions with `esp_timer` one-shots of about 100 µs to 1.4 ms and runs at 500 samples per
second in the V3 config (`adcRates`). The shim (`esp_timer.cpp`) provides:

- `esp_timer_get_time()`: a 64-bit microsecond clock built on the core's 32-bit `micros()`, which wraps every 71.6
  minutes. `micros()` can step back by about a millisecond while SysTick's interrupt is masked; the shim holds the last
  value then, and counts a wrap only for a jump that lands below the last value by more than half the range. Treating
  the step back as a wrap would have given `DimmedPump` an `elapsed` of about 4295 s and wound up the pressure
  controller.
- Up to four one-shot timers on one 16-bit hardware timer, TIM3 (`GM_ESP_TIMER_INSTANCE`), armed for the earliest
  deadline. Its interrupt wakes the service task `esp_timer` (priority `configMAX_PRIORITIES - 2`), which runs the
  callbacks, as ESP-IDF's `ESP_TIMER_TASK` dispatch does. TIM3 is free in this config: `tone()` uses TIM10 and Servo
  TIM11, and `analogWrite()` does not use it here. The timer's interrupt priority, 14, is legal for
  `vTaskNotifyGiveFromISR()` (both reviewed on 2026-12-06, DERIVED).
- Before each re-arm the shim clears the timer's update flag: `setOverflow()` leaves it set and `resume()` does not
  clear it, so the interrupt would fire at once and the service task would spin and starve the control tasks.
- A wait is clamped to 40 s, because the core computes the overflow in 32 bits and overflows past about 42 s.

The ADC task then does blocking I2C. How much of the single core that costs is section 7.

### 6.2 I2C

The controller calls `Wire1.begin(sda, scl, clockHz)` (Arduino-ESP32) and hands `&Wire1` to the ADS1X15 driver.
STM32duino's `TwoWire` takes its pins from `setSDA()` and `setSCL()`, so `Wire1` is the shim's own object, a `GmTwoWire`
whose `begin(uint8_t sda, uint8_t scl, uint32_t clockHz)` sets the pins, begins and sets the clock. The BlackPill's I2C1
on PB7 (SDA) and PB6 (SCL) is the one bus. The pins are `uint8_t` on purpose: with `int` pins the overload would be
ambiguous under ISO C++ with `TwoWire::begin(uint8_t, bool, bool)`.

The STM32 core frees a stuck bus only in `TwoWire::begin()`, where the ESP32's driver keeps doing it. So after 3 failed
ADC steps in a row the port resets I2C1 and clocks the bus free (up to 9 clocks, as NXP UM10204 section 3.1.16
describes), at most every 0.5 s and backing off to 16 s while the failures go on (`gm_i2c_recovery_logic.h`, a hook in
`ADSAdc::loopTask()`; host test `test_i2c_recovery`, BlackPill sim `pressure.robot`). The stale-pressure stop covers the
time until then (section 4.5). On a stuck bus an ADC pass can take up to about 1 s, inside the task's 2 s timeout. A
real stuck bus has not been seen on the machine.

### 6.3 The J1 link

- **Port.** USART2 on PA2 (TX) and PA3 (RX) as `Serial2` (`-DENABLE_HWSERIAL2`); `GaggiMateServer` sets the pins with
  `Uart::setRx()` and `setTx()` before `begin()`. Framing is COBS with CRC-16, as upstream's `UartTransport`.
- **Speed.** 460800 baud, from one constant, `gm_uart::DEFAULT_BAUD` in `lib/NanoPbComm/src/uart/UartFraming.h`, which
  both ends and every env share, the stock ESP32 builds included. The bootloader on the board has the same speed built
  in (`static_assert` in `boot_update.cpp`), and `test_frozen_link` guards it ([firmware-update.md](firmware-update.md),
  the frozen path).
- **Receive.** STM32duino has no receive callback, so the server's pump task polls every 15 ms. The receive buffer is
  4,096 B (about 89 ms of the wire at 460800 baud) and the transmit buffer 1,024 B (DERIVED). The core's default 1 KB
  receive buffer, about 22 ms, was too thin for a 15 ms poll plus scheduling delay.
- **Transmit.** The core's `Uart::write()` spins while its buffer is full, so the remote log checks
  `Serial2.availableForWrite()` before each frame ([remote-log.md](remote-log.md)).

460800 baud works on the owner's cable and module (BENCH, 2026-12-06, L-157). The other STM32 port of GaggiMate runs J1
at 115200 because 460800 "caused signal issues" there (L-156). If the link misbehaves here, the signs are
`Dropped N invalid frames` warnings from `UartTransport` on either end, or `Link up` and `Link down` alternating. The
fallback is 115200: at that speed the longest frame (1,040 B) takes about 91 ms on the wire, well inside the link's 1 s
timeout, and the 4 KB receive buffer holds about 350 ms (DERIVED). Both ends must change together, since two different
speeds look like a link that never comes up, and each log names its speed (`Display link on UART ... @ <baud> baud` on
the controller, `Controller link on UART ... @ <baud> baud` on the module). Changing `DEFAULT_BAUD` would also cut off
the bootloader already on the board, which keeps 460800, so updates over J1 would stop until it is reflashed over the
ST-Link (DERIVED, code), and it would change the stock envs, so a lasting change belongs behind a build flag.

### 6.4 The pump and the zero-cross

The pump is dimmed by the PSM library (a git dependency): it counts zero-cross edges on PA0 (EXTI0, falling edge) and
drives the optotriac and triac on PA1, skipping whole mains cycles: at 50 Hz it acts on every second edge (`dividing down to
49Hz` in its start-up log, L-180). PSM calls `attachInterrupt()` with an `int` mode, as
Arduino-ESP32 and STM32 core 2 code does, which core 3 (ArduinoCore-API, `PinStatus`) rejects; the shim adds an `int`
overload, and `stm32_sources.py` force-includes the shim into PSM's sources. PSM ran on this chip under Gaggiuino, but
not on this core, with this RTOS or with these interrupt priorities. The EXTI's priority, 6, is below the kernel's
syscall ceiling, so a kernel critical section masks it and a zero-cross edge waits for its end; the longest known one,
the HX711 read, takes about 100 µs. `DimmedPump` holds a `zero_cross::WatchedPsm` that feeds the gate watchdog (section
4.5).

### 6.5 The thermocouple filter

The MAX31855K is read on software SPI (PA5 SCK, PA6 CS, PB4 MISO) every 250 ms. Upstream filters each valid sample as
`0.2 * sample + 0.8 * temperature`, starting from 0, so after a boot with the boiler at 93 C the reading is more than 5
C low until the 14th sample, about 3.25 s, while `Heater::loop()` runs its PID on it as soon as a setpoint above 0
arrives. The fail-safe resets the chip on purpose, so a hot boot is an expected path here. The STM32 build therefore
takes the first valid sample as it is and averages every later one in with upstream's weights, bit for bit
(`ThermocoupleFilter.h`, `filterSeeded`; host test `test/fork/test_thermocouple_filter`; the idea comes from the other
STM32 port, L-156). The change is defensive: with the stock module a controller restart drops the link and the module
goes to Standby, heater target 0. A hot restart has not been seen on the machine.

### 6.6 Controller updates over J1

The F411 has one flash bank, and the running application never erases or writes its own flash for an update: it has no
`Update` class. The F411's ROM bootloader cannot be reached over J1 (L-164), so updates over J1 go through the fork's
own bootloader; the ST-Link (SWD) and USB DFU (BOOT0 held at reset) stay the recovery paths.

- **`controller-stm32-blackpill`** (no slots). `UartOtaReceiverStm32.cpp` registers a handler on the OTA channel that
  answers from the link's own thread, with no task, queue or buffer. Its answers are those of the full receiver with a
  refusing `Update` (`UartOtaRefusal.h`, host test `test/fork/test_uart_ota_refusal`): `BEGIN` gets `BEGIN_FAILED` with
  value 1, a short `BEGIN` gets `MALFORMED`, `DATA` and `END` get `BAD_STATE`, `ABORT` gets `OK`, and anything else gets
  no answer. Without a handler the frame would be dropped and the display's updater would sit through its retries before
  failing. The full receiver, which `stm32_sources.py` leaves out, would cost a 6 KB task stack, a 2 KB queue and two 1
  KB buffers.
- **Slot builds.** The same file answers `INFO` from the two slot headers and hands `BEGIN` and `ACTIVATE` to the
  bootloader: if the machine is idle, every output goes off and the controller resets into the bootloader without an
  answer, and the bootloader answers the module's retransmit ([firmware-update.md](firmware-update.md)).

### 6.7 Settings

`Preferences.h` keeps one 256-byte blob in RAM, shared by every instance as NVS is shared by every namespace handle;
nothing survives a reset. The controller stores one blob (`machine-hw`, key `config`), and only for dual-boiler
machines, so the V3 never writes it. A persistent version would have to write flash only while heater, pump and valve
are off: a sector erase takes 0.25 to 2 s, and code that runs from flash is expected to stall meanwhile
([firmware-update.md](firmware-update.md), chip facts).

## 7. Open run-time risks

What follows is still unmeasured on the machine under load (R-16 in [the hazard log](../safety/hazard-log.md)).

- **ADC timing.** Blocking I2C at 500 SPS is estimated at 15 to 20 % of the single core (DERIVED, not measured).
  Pressure control depends on it. At idle on the bench: 500 conversions per second, no late wake-ups, and 1 or 2 stalls
  of 10 ms or more in every boot, all during start-up (BENCH, 2026-12-06, L-155). Not read under pump and heater load
  (R-03).
- **Stack sizes** are copies of the ESP32 figures (section 3.4). Idle readings exist (L-155, L-158); sizing them waits
  for brew, steam and link-loss paths (R-16).
- **The main stack** is 1 KB and serves every interrupt. Its margin at idle was 672 to 800 B (BENCH, L-155); an overflow
  faults at its MPU guard (section 3.4).
- **Zero-cross edges** can be delayed by kernel critical sections (section 6.4); whether that disturbs the pump on mains
  is not measured (R-04).
- **The task timeouts** come from code reading (section 4.3).
- **The HX711 read loop** is unreviewed on this core; no scale is fitted (section 1.3).

## 8. Pitfalls of the STM32 core and toolchain

Each of these cost the port time, and each explains part of the shim.

1. **Toolchain.** PlatformIO's `ststm32` defaults to GCC 7.2, too old for the controller's C++17; the env pins
   `platformio/toolchain-gccarmnoneeabi@~1.120301.0`. GCC 12 is stricter than the ESP toolchain about `[[noreturn]]` on
   a first declaration (section 2.5).
2. **Core 3.x is ArduinoCore-API.** `attachInterrupt()` takes a `PinStatus` enum (section 6.4). `HardwareSerial` is the
   abstract base and the pin setters are on `Uart`. `Serial2` exists only with `-DENABLE_HWSERIAL2`. Pin names such as
   `PA15` are macros from the variant header, so `ControllerConfig.h` compiles only after `Arduino.h`.
3. **No `std::mutex`.** arm-none-eabi's libstdc++ has no gthreads, and adding one to namespace `std` is undefined
   behaviour. The one use, in `HeaterCoordinator`, names its mutex through an alias: `std::mutex` on the ESP32,
   `gm::Mutex` (`gm_mutex.h`, a FreeRTOS mutex) here. It must not be constructed before the scheduler runs.
4. **`delay()` spins** under FreeRTOS unless `yield()` sleeps (section 3.1).
5. **Kernel critical sections before the scheduler** leave interrupts masked on Cortex-M, so setup runs inside a task
   (section 3.1). FreeRTOS calls from static constructors (the `Endpoint` queue and mutex) only leave interrupts masked
   until the scheduler starts, and SysTick and USB are not among the masked ones (reviewed 2026-12-06, DERIVED).
6. **The core's fault paths leave the outputs on** and its fault handlers blink PC13, the valve (section 4.2).
7. **USB CDC.** `USBSerial::operator bool()` sleeps 10 ms and `USBSerial::write()` spins (section 5); the descriptor
   strings come from `USB_MANUFACTURER_STRING` and `USB_PRODUCT_STRING` (section 2.6).
8. **Timers.** `setOverflow()` overflows its 32-bit product past about 42 s, and `resume()` leaves the update flag set
   (section 6.1).
9. **newlib-nano** prints nothing for `%f` without `-Wl,-u,_printf_float` (section 2.6).
10. **Library placement.** A library in `lib/` is offered to every env (section 2.1).
11. **Stock image line numbers.** A guarded line above a stock log call changes the stock image (section 2.5).

PlatformIO's own gotchas, such as the build folder being wiped when the set of source file names changes, are in
[troubleshooting.md](../development/troubleshooting.md).

## 9. Building and flashing

```bash
export PYTHONUTF8=1
python -m platformio run -e controller-stm32-blackpill     # the controller, without the bootloader
python -m platformio run -e controller-stm32-blackpill-a   # slot A, as the board runs it
python -m platformio run -e controller                     # stock: must stay identical to the base (section 2.5)
```

The first run downloads the `ststm32` platform, the GCC 12 toolchain, the STM32 core and the libraries; on the owner's
PC it took about 15 minutes, almost all of it download, so run it in the background. In a new checkout run
`python fork/scripts/dev/prepare_checkout.py` once first. `fork/scripts/build/build_controller_images.sh` builds both
slot builds for the module's image. Tests: the host tests (`python -m platformio test -e native`) and the BlackPill
simulator (`bash fork/scripts/sim.sh stm32 test`), both in [testing.md](../development/testing.md).

**Flashing.** A new controller normally reaches the BlackPill through the module, which installs the slot builds it
carries over J1 ([firmware-update.md](firmware-update.md), [releasing.md](../runbooks/releasing.md)). The ST-Link is for
recovery and the bootloader, with the machine unplugged at the wall: the envs upload over it
(`upload_protocol = stlink`, through OpenOCD, which PlatformIO downloads on first use) with `-t upload`. Flash
`stm32-bootloader` once, then a slot env, whose upload writes `slot.bin` at the slot's address and erases the other
slot's first sector. With the BlackPill's USB-C also plugged in, leave the ST-Link's 3.3 V wire off.

Without an ST-Link, set `upload_protocol = dfu`, put the BlackPill in DFU mode (hold BOOT0, tap NRST, release BOOT0) and
upload the same way. PlatformIO's DFU upload uses `dfu-util`, which on Windows usually needs the WinUSB driver on the
"STM32 BOOTLOADER" device (UNVERIFIED here). The tool used for Gaggiuino updates also works: STM32CubeProgrammer,
writing `.pio/build/controller-stm32-blackpill/firmware.bin` at `0x08000000`. Both ways write
`controller-stm32-blackpill`, which replaces the bootloader.

## 10. The owner's hardware against upstream GaggiMate

| Area | Owner's hardware | GaggiMate upstream | How the port covers it |
|---|---|---|---|
| Controller MCU | STM32F411 BlackPill, no radio | ESP32-S3 | This port ([ADR 11](../adr/0011-goal-a-drop-in-software-swap.md)): no BLE, updates through the fork's bootloader, RAM-only preferences |
| Display unit | Generic ESP32-S3 N16R8 headless module on J1, UART on GPIO17/18, SD breakout on GPIO10 to 13 | Headless PCB: UART 43/44, SD 39 to 42 | `env:display-headless-n16r8` sets the pins with build flags ([ADR 10](../adr/0010-display-the-owner-generic-esp32-s3.md), [module.md](../hardware/module.md)) |
| Link | J1, USART2 (PA2/PA3): 5 V, TX, RX, GND | UART (L-102) or BLE | UART only, on the same cable; both ends change firmware together (L-134) |
| Thermocouple | MAX31855K on software SPI | MAX31855 | Pin names only |
| Pressure ADC | ADS1015 expected (L-041), 5 V, address 0x48 | ADS1115 hard-coded (L-120) | Patched behind `GM_ADC_ADS1015` ([ADR 7](../adr/0007-patch-adsadc-for-the-ads1015-behind.md)). The boot check identified an ADS1015 by its conversion time (BENCH, L-155); the marking on U4 is still unread ([#190](https://github.com/pvyleta/gaggimate/issues/190)) |
| Pump | Optotriac and triac, zero-cross, falling edge | PSM dimming, zero-cross, falling edge | Same scheme. The last PSM argument is 4 here and 6 in Gaggiuino (L-122, R-04) |
| Heater, valve, SSR2 | PA15, PC13, PA8 | `heaterPin`, `valvePin`, `altPin` | Pin names only. SSR2 is the grinder relay (L-126) |
| Scale | None fitted on J8 (L-003) | Dual HX711, or a Bluetooth scale on the display | The hardware scale disables itself at boot (L-140). A Bluetooth scale pairs with the module's own radio. Weight targets without a scale use upstream's virtual scale, enabled in the module's build ([ADR 12](../adr/0012-weight-targets-without-a-scale-upstream.md)) |
| ToF, LED controller | None fitted | Add-ons on the 4-pin peripheral port | Port disabled in the V3 config, probing compiled out (L-140) |
| Switches | PC14, PC15, dry contacts | `INPUT_PULLUP` inputs (L-123) | Pin names only |
| Pressure transducer | 0 to 12 bar (1.2 MPa), 0.5 to 4.5 V ([#196](https://github.com/pvyleta/gaggimate/issues/196)) | 0 to 16 bar by default | A setting, 12 bar on the owner's machine (L-124) |
| Board detect | None | Divider on GPIO11 / GPIO40 | Skipped: a fixed config ([ADR 8](../adr/0008-skip-board-detection-in-the-gaggiuino.md), section 3.2) |
| Updates | Gaggiuino, flashed over USB | Web flasher, and OTA from upstream's releases in the web UI | The module updates over Wi-Fi from the fork's releases, or a test build by its tag ([ADR 17](../adr/0017-the-module-updates-over-wi-fi.md), [releasing.md](../runbooks/releasing.md)); it brings the BlackPill to the slot builds it carries, over J1 ([firmware-update.md](firmware-update.md)). The ST-Link, USB DFU and the module's own USB stay for recovery |
