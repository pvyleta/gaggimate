# Faults, watchdogs and protective stops on the BlackPill

This is the reference for every way the STM32 controller on the BlackPill switches the heater, pump and valve off by
itself, and for how it records and reports such a stop. It covers the control code's own cut-offs, the fail-safe stop, the
task watchdog, the fault traps, the post-mortem record, the zero-cross watchdog of the pump's gate, the heater-rise check,
the bring-up diagnostics and the test builds that fault on purpose. It is for whoever changes the
controller or reads its log after a stop; [AGENTS.md](../../../AGENTS.md) hard rule 1 names the paths that must never be
weakened, and [mains-test-rules.md](../safety/mains-test-rules.md) says how they are tested on mains.

Status words: VERIFIED (read in the source, a datasheet or the ARM manual), DERIVED (reasoned from them), UNVERIFIED (not
confirmed), BENCH (seen on the owner's board or machine). Host-tested and sim-tested mean the PC only, not the machine.

## 1. The stops at a glance

The four outputs that switch a load are named once, as compile-time constants in flash, in
`fork/stm32/lib/board/src/GaggiuinoV3Outputs.h`: the heater (SSR1, PA15), SSR2 (PA8), the pump's gate (PA1) and the
valve SSR (PC13). Each switches its load on with a high level. The controller's config and every stop below use that list.

This table defines the stops' limits, the ones AGENTS.md hard rule 1 protects among them. A row with a limit names the
constant that holds it and the file of that constant (VERIFIED against the code on 2026-12-12). Every other doc that
gives one of these numbers copies it from here and links here; a change of a limit starts in the code, then this table.

| Stop | What it watches | What it does | Limit | Code | More |
|---|---|---|---|---|---|
| Outputs off at start | Nothing: it runs first | The bootloader's first instructions, then the image's `__wrap_SystemInit()` (the first call of its `Reset_Handler`), then `setup()`, drive the four outputs to their off level before anything else runs | The pins float from the reset to the first of these, microseconds (R-07; H-04) | `fork/stm32/bootloader/boot_start.cpp`; `__wrap_SystemInit()` in `fork/stm32/lib/runtime/src/gm_failsafe.cpp`; `setup()` in `fork/stm32/app/main.cpp` | [firmware-update.md](firmware-update.md) |
| Boiler over-temperature cut-off | The filtered boiler reading | `thermalRunawayShutdown()`: heater, pump, valve and SSR2 off, error 4 to the module, latched until a restart | Above 170 C (`MAX_SAFE_TEMP`), checked every 250 ms (`MAX31855_UPDATE_INTERVAL`) | `Max31855Thermocouple::loop()`; `MAX_SAFE_TEMP` in `lib/GaggiMateController/src/peripherals/TemperatureSensor.h`, the interval in `Max31855Thermocouple.h` next to it | 1.1 |
| Boiler sensor-error cut-off | Every thermocouple read | The same shutdown | 10 failed reads among the last 20 (`MAX31855_MAX_ERRORS`: `MAX31855_ERROR_WINDOW` 20 times `MAX31855_MAX_ERROR_RATE` 0.5); a read fails when the chip reports a fault or reads 0 C or below | `Max31855Thermocouple::loop()` in `lib/GaggiMateController/src/peripherals/Max31855Thermocouple.cpp`; the constants in `Max31855Thermocouple.h` | 1.1 |
| Heater held off until the first valid read | The filtered boiler reading and the failed-read count | `Heater::loop()` keeps the heater's output off while the sensor is in error; not latched | A filtered reading of 0 C or below, which it is from the start until the first valid read, or the failed-read count at its limit (`isErrorState()`) | `Max31855Thermocouple::isErrorState()` in `Max31855Thermocouple.cpp`; `Heater::loop()` in `lib/GaggiMateController/src/peripherals/Heater.cpp` | 1.1 |
| Autotune abort | The reading during an autotune | Ends the autotune, then the same shutdown | Sensor in error, or above 125 C (`MAX_AUTOTUNE_TEMP`) | `Heater::loopAutotune()`; `MAX_AUTOTUNE_TEMP` in `lib/GaggiMateController/src/peripherals/Heater.h` | 1.1 |
| 20 s link-loss stop | Pings from the module | `stopOutputs()` on every loop pass, error 5, the link dropped once; cleared by the next ping | No ping for 21 s (`PING_TIMEOUT_SECONDS` is 20, compared in whole seconds) | `GaggiMateController::loop()`, `handlePingTimeout()`; `PING_TIMEOUT_SECONDS` in `lib/GaggiMateController/src/GaggiMateController.h`, the comparison in `fork/lib/gm_hooks/src/GmLinkWatch.h` | 1.1 |
| Pressure sensor error | Samples from the pressure ADC | After 100 ms without one, a pump with a pressure or flow target is held off; after 1 s of that, `stopOutputs()` and error 66, which clears after 1 s of samples | 100 ms, 1 s, 1 s | `gm_pressure_guard_logic.h`, `DimmedPump::holdForStalePressure()`, `GmControllerHooks::checkPressureReading()` | 1.1, [stm32-port.md](stm32-port.md) |
| Zero-cross watchdog of the pump's gate | Mains zero-cross edges and the gate pin | Cuts the gate from the 1 ms tick and latches a fault; then `zeroCrossShutdown()`: `stopOutputs()`, error 64 until a restart | The gate is low 26 to 27 ms after the last edge | `gm_zero_cross*`, `GmControllerHooks::zeroCrossShutdown()` | 6 |
| Latch hold | The outputs while error 4, 64, 65 or 66 stands | `stopOutputs()` again | Every loop pass, about 250 ms; in every STM32 build | `GmControllerHooks::holdLatch()`, `LatchHold.h` | 7.3 |
| Heater-rise check | Heater output and the boiler reading | `stopOutputs()`, error 65 until a restart | Heater at 80 % or more, pump off, reading between 0 and 95 C, not 3 C up within the window: 10 to 45 s from the autotune's step response, before one 35 s for the profiles of ADR 44 and 45 s otherwise | `HeaterRiseGuard.h`, `GmControllerHooks::checkHeaterRise()`, `heaterRiseShutdown()`; `GM_HEATER_RISE_TRIP`, set in `controller-stm32-blackpill` ([ADR 43](../adr/0043-the-heater-rise-check-is-on.md)) | 7 |
| Task watchdog | Marks of seven control tasks | The fail-safe stop (`task-stall`), then the hardware watchdog's reset | 1 or 2 s per task (`TIMEOUT_MS`); 15 s for start-up (`STARTUP_BUDGET_MS`) | `gm_task_watchdog*`; the budgets in `fork/stm32/lib/runtime/src/gm_task_watchdog_logic.h` | 3 |
| Hardware watchdog (IWDG) | Reloads from the task watchdog's supervisor | Resets the chip | 2 s nominal (`kHardwareTimeoutUs`), 1.4 to 3.8 s | `fork/stm32/lib/runtime/src/gm_task_watchdog.cpp` | 3.3 |
| Fail-safe stop | Faults, NMI, unused vectors, `Error_Handler`, a failed `configASSERT`, stack overflow, a failed allocation, `abort()`, a task stall | Interrupts masked, the four outputs off through the GPIO registers, a record written, then a spin without watchdog reloads | At once; the reset follows within the IWDG timeout | `gm_failsafe.cpp` | 2 |
| Fault traps | Null pointers, integer division by zero, code in RAM, stack overflows | Make them fault, which ends in the fail-safe stop | At the faulting instruction | `gm_fault_traps*` | 4 |
| Entry into an update | Whether the machine is idle | Refuses unless idle, then `stopOutputs()` before the reset into the bootloader, which never switches an output on | | `GmControllerHooks::enterUpdate()` | [firmware-update.md](firmware-update.md) |

The zero-cross row's 26 to 27 ms rest on `EDGE_TIMEOUT_MS`, 25 ms, in
`fork/stm32/lib/runtime/src/gm_zero_cross_logic.h`: the 1 ms tick cuts the gate once more than 25 ms have passed without
an edge (section 6.3).

### 1.1 The control code's own stops

These end in one of three functions of `GaggiMateController` (`lib/GaggiMateController/src/GaggiMateController.cpp`):

- `stopOutputs()`: the heater stopped (setpoint 0, autotune ended, relay off at once), pump power 0, the valve closed and
  SSR2 off (on a dual-boiler config the second heater, refill and aux instead), and retained demands cleared.
- `thermalRunawayShutdown()`: the same outputs off, then `errorState = ERROR_CODE_RUNAWAY` and the error sent. It returns at
  once while that error stands, so the error latches until the controller restarts.
- `zeroCrossShutdown()`: section 6.4.

While `errorState` is not `ERROR_CODE_NONE`, or an update over J1 runs, the comms handlers refuse boiler, pump, valve and
autotune commands. Each time the link comes up, the controller sends its error again.

| Error | Name (`lib/NanoPbComm/src/GaggiMateComm.h`) | Raised by | Cleared by | The module |
|---|---|---|---|---|
| 4 | `ERROR_CODE_RUNAWAY` | The boiler cut-offs, an autotune abort | A restart only | Ends the process, goes to Standby, shows "Temperature error, restart..." |
| 5 | `ERROR_CODE_TIMEOUT` | The link-loss stop (not sent: the link is down) | The next ping | Ignores it |
| 64 | `ERROR_CODE_ZERO_CROSS` | The zero-cross watchdog (fork only) | A restart only | Ends the process, goes to Standby, shows "Pump zero-cross lost, restart..." |
| 65 | `ERROR_CODE_HEATER_RISE` | The heater-rise check (fork only) | A restart only | Ends the process, goes to Standby, shows "Boiler not heating, check thermocouple" |
| 66 | `ERROR_CODE_PRESSURE_SENSOR` | The stale-pressure guard (fork only) | Itself, after 1 s of samples | Ends the process, goes to Standby, shows "Pressure sensor error" |

64, 65 and 66 are outside upstream's `gaggimate.ErrorCode`, far above its codes, so that a code upstream adds later cannot take
their value.

**Boiler cut-offs** (upstream's code, unchanged; VERIFIED). The thermocouple task reads the MAX31855 every 250 ms
(`MAX31855_UPDATE_INTERVAL`). At the start of each pass `Max31855Thermocouple::loop()` calls the shutdown when the filtered
reading is above 170 C (`MAX_SAFE_TEMP`) or when 10 of the last 20 reads failed (`MAX31855_ERROR_WINDOW` 20,
`MAX31855_MAX_ERROR_RATE` 0.5). A read fails when the chip reports a fault or reads 0 C or below. So the stop comes up to
250 ms after the reading that caused it, and every later pass calls it again (host test, L-T83-1). The heater also holds its
output off while the sensor is in error (`isErrorState()`: the error count at its limit, or a filtered reading of 0 C or
below, which means no valid read yet). The code calls these cut-offs "thermal runaway"; none of them sees a sensor that
still reads part of the heat (section 1.2).

**Autotune.** `Heater::loopAutotune()` checks the sensor on every control cycle. A sensor in error, or a reading above
125 C (`MAX_AUTOTUNE_TEMP`), ends the autotune with the heater off and calls the same shutdown.

**Link-loss stop.** The module pings every 2 s. `GaggiMateController::loop()` calls `handlePingTimeout()` when
`(now - lastPingTime) / 1000 > PING_TIMEOUT_SECONDS`. The division is in whole seconds, so it acts once 21 s have passed
since the last ping, at the next loop pass (VERIFIED; BENCH: 21 s after a boot with no module, L-155). From then on every
loop pass calls `stopOutputs()`. The first one also sets `ERROR_CODE_TIMEOUT` and drops the link, unless another error
stands, which it keeps (a communication timeout must not turn a latched fault into a recoverable one). A real ping clears
the timeout; a reconnect alone restarts the 20 s window but leaves the error. The check and both changes of the error are in
`fork/lib/gm_hooks/src/GmLinkWatch.h` (#239): the time since the last ping is an unsigned difference, right across
`millis()`'s wrap after 49.7 days, and the last ping is read before the clock, since a ping that the link's dispatch
task (`GmDispatch`) records after the clock's reading would make that difference wrap to a huge age. The error changes
from NONE to the timeout and back each in one compare-and-set, so that a fault the thermocouple task latches at the same
moment is never overwritten or cleared (host-tested: `test/fork/test_link_watch`).

**Pressure sensor error** (T-72; the I2C bus recovery that comes with it is in [stm32-port.md](stm32-port.md)). A
pressure reading with no new sample for 100 ms (`STALE_MS`) is stale: the controller reports 0 bar instead of the frozen
value, and `DimmedPump` holds a pump that has a pressure or flow target off, since neither can be regulated without a
reading (a plain power command runs on). If the reading stays stale for 1 s (`FAULT_MS`) while the pump has such a target,
`checkPressureReading()` on the loop task sets error 66 and calls `stopOutputs()`. After 1 s of samples without a gap
(`CLEAR_MS`) it clears the error by itself and sends `ERROR_CODE_NONE`. It changes `errorState` only from none to 66 and
back, each in one compare-and-set, so it never overwrites or clears a thermal fault. Rules in
`fork/stm32/lib/runtime/src/gm_pressure_guard_logic.h`.

### 1.2 What none of them sees

- **A reading that rises with the heater, only too little or offset** (R-26 in the
  [hazard log](../safety/hazard-log.md#h-02-the-boiler-overheats-while-its-reading-looks-normal)): a thermocouple resting loosely on the boiler, a short close to it, an
  amplifier with a large offset. In a build with the heater-rise check off (T-95 up to ADR 43), also a thermocouple off
  the boiler that reads a valid room temperature ([R-T95-1](../safety/hazard-log.md#h-02-the-boiler-overheats-while-its-reading-looks-normal)).
- **An output stuck on in hardware**: a shorted optotriac or triac, a welded relay. No firmware can switch that off.
- The stops that remain for those: the resettable cutout in series with the heater (180 to 185 C) and the boiler's thermal fuse (180 C), whichever opens first ([hazard log](../safety/hazard-log.md#the-layers)), and the module's standby timeout, 15 minutes by default,
  which can be switched off and depends on the module and the link.

## 2. The fail-safe stop

### 2.1 What enters it

In every STM32 build, with no flag, these all end in `gm_failsafe_stop()` or one of its twins in
`fork/stm32/lib/runtime/src/gm_failsafe.cpp`:

- the fault exceptions HardFault, MemManage, BusFault and UsageFault, and NMI;
- every interrupt vector that nothing in the build handles (section 2.3);
- the core's `Error_Handler()` and `_Error_Handler()`, for example for a clock that does not start, redirected in
  `fork/stm32/lib/compat/src/hal_conf_extra.h`;
- a failed `configASSERT`, and the FreeRTOS stack-overflow hook (check method 2) and malloc-failed hook, set in
  `fork/stm32/lib/compat/src/STM32FreeRTOSConfig.h`;
- `_exit()`, where newlib's `abort()` ends, and with it `assert()`, `std::terminate` and a pure virtual call;
- the task watchdog's supervisor, when a task's mark is stale (section 3).

Left to the core and the libraries, every one of these paths ended with the outputs at their last level (VERIFIED in the
installed sources, L-142). That is why each is taken over, and how:

- **Fault handlers.** STM32duino FreeRTOS 10.3.3 defines `HardFault_Handler`, `BusFault_Handler` and `UsageFault_Handler`
  as strong symbols that blink `LED_BUILTIN`, and the library is linked as objects, not as an archive, so a second
  definition would not link. `fork/scripts/build/stm32_sources.py` renames the library's copies when it compiles
  `STM32FreeRTOS.c`, so the vector table gets the fork's. `LED_BUILTIN` is also set to PB1, a spare pin, because the
  variant's default, PC13, is the valve SSR on this board.
- **`MemManage_Handler` and `NMI_Handler`** are, in the startup file, weak aliases of its `Default_Handler` loop, like the
  unused vectors (section 2.3); the fork's strong handlers replace them.
- **`Error_Handler()`.** The PlatformIO STM32 builder defines `NDEBUG`, so the core's `Error_Handler()` and
  `_Error_Handler()` are `while (1)` macros in `stm32_def.h`, defined only if not defined yet. The core reads the optional
  `hal_conf_extra.h` before that, so defining them there sends every call to the stop. The variant's
  `SystemClock_Config()` calls `Error_Handler()` when the clocks fail to start, before `setup()`. Without `NDEBUG` the core
  would declare `_Error_Handler()` as a weak function instead, so `hal_conf_extra.h` stops the build with `#error` then.
- **FreeRTOS.** `FreeRTOSConfig_Default.h` makes `configASSERT` mask interrupts and spin, and sets
  `configCHECK_FOR_STACK_OVERFLOW` and `configUSE_MALLOC_FAILED_HOOK` to 0, all three without `#ifndef`. The library reads
  `STM32FreeRTOSConfig.h` instead of that file when one is on the include path, so the fork's file includes the default and
  redefines the three, rather than adding to it.
- **Allocation.** The heap is newlib's (`heap_useNewlib_ST.c`); with the hook enabled, its `_sbrk` calls
  `vApplicationMallocFailedHook()` when `malloc` or `new` finds no memory. A failed allocation therefore stops the
  controller even where the caller would have coped with a null pointer. The trade is deliberate: in this build a null from
  `new`, from a FreeRTOS create call (the controller asserts on its queue) or from the `Wire` buffers already ended in a
  stop or a spin, so no working path is known to be lost (DERIVED).
- **`_exit()`.** The core's own is a weak loop that leaves the outputs as they were; the fork's strong one ends in the stop.

### 2.2 What it does

1. It masks every interrupt, so nothing runs after it; the zero-cross interrupt would otherwise switch the pump back on.
2. It drives the four outputs to their off level through the GPIO registers, from the table in flash. It finds each pin
   without touching RAM: through the core's `const` pin table `digitalPin[]`, in flash (the same `digitalPinToPinName()`
   lookup `digitalWrite()` uses), not through the controller's config object, which is built at run time in RAM, nor
   through the core's port table `GPIOPort_list`, which is in RAM too; the port's address is GPIOA plus 0x400 per port. It
   first enables the port's clock (a fault before `setup()` can find it off), then writes the output level, then push-pull,
   then output mode, so the pin never drives its on level. The mode write also takes a pin back from a timer or from JTAG
   (PA15 is JTDI after reset), where the data register has no effect.
3. It turns the MPU off (`gm_fault_traps_stop()`), so that no stack guard can fault the reads that follow.
4. It records why it stopped in the RTC backup registers (section 5), and keeps the reason in `gm_fault_reason` for a
   debugger.
5. It spins, driving the outputs off again on every turn, and never reloads the watchdog. Once IWatchdog runs, the chip
   resets within its timeout and boots with the outputs off again.

It uses no heap, no kernel and no Arduino API, since any of them may be what failed. It reads memory it cannot trust (a
stacked frame, a task name) only after the outputs are off, and only if the address lies in RAM.

### 2.3 Unused vectors

The 32 vectors that pointed at the startup file's `Default_Handler` (DebugMon, WWDG, PVD, TAMP_STAMP, RTC_WKUP, RTC_Alarm,
FLASH, RCC, ADC, FPU, SDIO, SPI1 to SPI5, and DMA1 and DMA2 streams 0 to 7) are strong aliases of one handler,
`gm_unused_vector`, which stops with `unused-vector`; the record's IPSR names the vector. Without it, an interrupt enabled
with no handler would spin at interrupt level with the outputs at their last level until the watchdog reset the chip
(1.4 to 3.8 s), and leave no trace. Nothing in this build is known to enable one.

The list is written by hand and held to the linked image by `fork/scripts/build/stm32_sources.py`: a controller build
fails if `Default_Handler` is still linked, which names the vectors the list misses.

Checked in the build (VERIFIED, L-152): no object or archive defined any of the 32 (`nm` over every `.o` and `.a` of the
build). The vector table (`.isr_vector`, 102 entries) has no entry at `Default_Handler`, whose section the linker discards,
32 entries at `gm_unused_vector`, and every other entry at the handler the core or a library defines (EXTI, TIM1 to TIM5 and
TIM9 to TIM11, I2C1 to I2C3, USART1, 2 and 6, OTG_FS; SVC, PendSV, SysTick; the five fault handlers). The aliases cost no
code. A library added later that defines one of these names either breaks the link (a strong definition) or loses its
vector to the stop (a weak one, which then stops the controller and says so in the record). Repeat the check when adding a
library that uses interrupts: list the names at `Default_Handler`'s address in `firmware.elf` with `arm-none-eabi-nm`
(none expected), and `nm` the build's objects for the 32 names (only the fail-safe's object, `gm_failsafe.cpp.o`,
expected).

### 2.4 The fault stack

The exception vectors switch the main stack pointer to a 512-byte stack of their own, `gm_fault_stack` (in `.bss`, under no
guard), before they call the stop. Each vector is a naked function: it picks the stacked frame by bit 2 of EXC_RETURN (main
or process stack), switches the stack and branches to a C function with the frame and EXC_RETURN as arguments, so it reads
no memory before the outputs are off. A handler entered with a damaged or exhausted stack has room, and a frame that a
fault inside an interrupt stacked near the top of the main stack is still intact when the stop reads its PC and LR.

### 2.5 Limits

- The stop cannot hold the outputs off through the reset. They float from the reset until the bootloader's first
  instructions drive them off ([R-07](../safety/hazard-log.md#h-04-loads-switch-on-at-power-up-or-reset-before-the-firmware-runs)). A fault that repeats becomes a restart loop with the
  outputs off most of the time; the record's `count` shows it (section 5.4).
- If the supervisor itself stops (a scheduler that no longer switches, interrupts left masked), nothing reloads IWatchdog
  and the chip resets, but the outputs stay at their last level until then.
- A stop before `setup()` has started the application's watchdog (a fault in a static constructor, a clock that does not
  start) is recorded and spins. In the slot builds the machine runs, the bootloader starts every slot with the watchdog at
  its longest, 22 s with the fastest LSI clock and 62 s with the slowest, so the chip resets within that (DERIVED from
  `startSlot()` in `fork/stm32/bootloader/boot_main.cpp`). The plain `controller-stm32-blackpill` build, which has no
  bootloader, waits for a manual reset.
- If writing the record faulted (it should not), the outputs would already be off, and the chip would lock up until the
  watchdog reset it, with no record.

## 3. The task watchdog

### 3.1 Marks and the supervisor

Each watched task calls `gm_task_alive()` as it runs, normally once per pass and inside long control loops: one read of the
tick counter and one 32-bit store, with no lock, and nothing else in any build (`fork/stm32/lib/runtime/src/gm_task_watchdog.h`;
the diagnostics and the test-fault builds only read the marks). A supervisor task,
`taskwdt` (`gm_task_watchdog.cpp`, 768 B of stack), runs at the highest priority (`configMAX_PRIORITIES - 1`, above the
`esp_timer` service and the kernel's timer task), so a task that hogs the processor cannot starve it. Every 100 ms
(`CHECK_PERIOD_MS`) it copies the marks and asks `task_watchdog::Checker` (`gm_task_watchdog_logic.h`). If every mark is
fresh, it reloads IWatchdog. If one is stale, it stores the task in `gm_stalled_task` and calls
`gm_failsafe_stop(GM_FAULT_TASK_STALL)`. Only the supervisor reloads IWatchdog, so a dead control task is caught even while
the loop runs. It takes no lock and enters no critical section, so it cannot hold up a control task. Times are ticks of the
1 ms FreeRTOS tick, which runs from the crystal.

| Task | Label | Code | Timeout, ms | Longest normal gap, ms (DERIVED) |
|---|---|---|---|---|
| Loop | `loop` | `controllerTask` in `fork/stm32/app/main.cpp`: `GaggiMateController::loop()`, with the link-loss stop | 2000 | 250: one pass, most of it `delay(250)` |
| Heater | `heater` | `Heater::loopTask`: PID every 10 ms | 2000 | 1000: an autotune marks once per control cycle of up to 999 ms |
| Thermocouple | `tc` | `Max31855Thermocouple::monitorTask`: the boiler reading and its cut-offs | 1000 | 250 |
| ADC | `adc` | `ADSAdc::loopTask`: the pressure readings | 2000 | 1000: on a stuck I2C bus a pass makes up to five transfers, each allowed 100 ms to start and 100 ms to end |
| Pump | `pump` | `DimmedPump::loopTask`: pressure control, the PSM level | 1000 | 17 |
| Brew switch | `brew` | `DigitalInput::loopTask` | 2000 | 100 |
| Steam switch | `steam` | `DigitalInput::loopTask` | 2000 | 100 |

The longest normal gaps are `LONGEST_PASS_MS` in `gm_task_watchdog_logic.h`, read from the code and used only by the tests.
Each timeout is at least twice the longest normal gap (the host test `test/fork/test_task_watchdog` checks that), so a busy
pass or a burst of log output does not stop the machine, and a heater or pump left on by a dead task is switched off within
about 2 s. The timeouts rest on these pass lengths, not on measurements; an upstream change to the timing of `Heater`,
`DimmedPump`, `ADSAdc` or `Max31855Thermocouple` has to be checked against them. On the owner's board at idle the gaps were
249, 10, 249, 3 and 17 ms for the first five (BENCH, L-155), and an autotune on the machine ran with heater mark gaps of
999 and 1000 ms and no reset (BENCH, T-27, L-167).

An autotune runs the whole tune inside one call of `Heater::loop()`, and its baseline holds the heater off for about 6 s
(six samples by default, one per control cycle of about 1 s). A mark only after `loop()` returned would trip the 2 s
timeout, so `Heater::loopAutotune()` marks the heater task at the start of every control cycle (DERIVED from source,
L-163).

A dead switch task switches nothing on, but its rocker could no longer stop a shot or leave Steam mode, so both switch
tasks are watched, one slot each, so that a dead one is caught while the other runs on. `DigitalInput::watchAs()` names the
slot (an atomic store, since the task already runs), and `GmControllerHooks::setupDone()` sets it for both rockers
on the loop task, after `setup()` and before the loop's first mark; an input with no slot marks nothing. Watching them can
only add a reason to stop: a switch task starved for 2 s by higher-priority tasks stops the machine, as the thermocouple
task at the same priority already would.
New tasks go into the list before `TASK_COUNT`, so that a record's task number keeps its meaning.

### 3.2 Start-up

A task is stalled when it has marked and its last mark is older than its timeout, from its first mark on. A task that has
never marked is stalled when start-up is over (the loop task has marked) and its timeout has passed since, or, while
start-up is not over, when 15 s (`STARTUP_BUDGET_MS`) have passed since checking began. Start-up ends at the loop task's
first mark, after `controller.setup()` has created every other watched task. On a good board `setup()` and one pass take
about 8 s: the 5 s boot delay, up to 1.2 s waiting for an HX711 that is not fitted, 1 s of
zero-cross counting and a 250 ms pass (DERIVED). A task that never starts is caught within 15 s plus its timeout of boot at
the latest.

Two consequences, both deliberate (DERIVED). An ADC that does not answer at boot makes `ADSAdc::setup()` return before it
creates its task, so about 2 s after start-up the supervisor stops the controller, on every boot, where stock firmware would
run on without pressure readings. And the list fits the V3 config only (`GAGGIUINO_V3_STM32`): a config without one of
these tasks would stop the same way.

A mark stores `tick | 1`, so that a mark at tick 0 after the counter's wrap (every 49.7 days) does not read as "never", and
the comparisons are signed, so the wrap does not matter. If the supervisor cannot be created, `gm_task_watchdog_start()`
stops at once (`task-stall`, task `supervisor`) rather than run unwatched.

### 3.3 The hardware watchdog

`gm_task_watchdog_start()`, called from `setup()` before the scheduler starts, starts IWatchdog with 2 s
(`kHardwareTimeoutUs`), which is 1.4 to 3.8 s over the LSI clock's 17 to 47 kHz. Starting it before the scheduler means a
scheduler that never runs the supervisor still ends in a reset. It only has to catch a supervisor that stops and to end a
stop; the tasks themselves are timed on the tick. A stop's reset comes 1.4 to 3.8 s after the supervisor's last reload.

## 4. Fault traps

### 4.1 Why

Every fault the Cortex-M raises ends in the fail-safe stop. Without the traps, some bugs raise nothing on this chip, and the
firmware runs on with bad data and the outputs as they were:

- A read through a null pointer. With BOOT0 low the F411 mirrors flash at address 0, so the read returns the bootloader's
  bytes, and a call through one runs them.
- An integer division by zero returns 0 (`CCR.DIV_0_TRP` is clear after reset). On the ESP32, the platform the controller
  code is written for, it raises an exception.
- A stack overflow. FreeRTOS's check (method 2) looks only at a task switch, after the overflow has overwritten whatever lies
  below the stack (another task's control block, heap data); an overflow of the main stack runs into the top of the heap,
  and nothing looks at all.
- A corrupted function pointer into RAM runs whatever lies there.

### 4.2 The traps

Code: `fork/stm32/lib/runtime/src/gm_fault_traps.cpp` and `gm_fault_traps.h`, with the pure parts in
`gm_fault_traps_logic.h` (host test `test/fork/test_fault_traps_logic`). In every STM32 build, with no flag. `setup()` calls
`gm_fault_traps_enable()` right after `gm_postmortem_boot()`, before anything else can fault. Not in the bootloader.

| Trap | How | A hit ends as |
|---|---|---|
| Integer division by zero | `SCB->CCR` `DIV_0_TRP`. The run-time library's 64-bit division has no instruction to trap: for a zero divisor it tail-calls `__aeabi_ldiv0` (in libgcc a weak `bx lr`, so the result would be a quiet 0 or all ones). The fork's `__aeabi_ldiv0` and `__aeabi_idiv0` divide by zero in hardware, which traps the same way, with the stacked LR in the code that divided. `UNALIGN_TRP` stays off: nanopb and packed structures make unaligned accesses on purpose, which the Cortex-M4 does in hardware | `stop=usagefault`, `cfsr=0x02000000` |
| Null guard | MPU region 1: 0x00000000 to 0x07FFFFFF (the boot alias of flash and the reserved space up to flash), no access, execute-never | `stop=memmanage`, `cfsr` with DACCVIOL and MMARVALID (`mmfar` = the address), or IACCVIOL for a call |
| SRAM execute-never | MPU region 0: 0x20000000 to 0x3FFFFFFF (SRAM and its bit-band alias) with the default map's attributes (normal memory, write-back, read and write) plus execute-never | `stop=memmanage`, `cfsr` IACCVIOL, `pc` = the RAM address |
| Main stack guard | MPU region 2: the lowest 32 B of the main stack (0x2001FC00 to 0x2001FC1F), no access | `stop=memmanage guard=msp` |
| Task stack guard | MPU region 3: 32 B near the low end of the running task's stack, no access, moved at every task switch (`traceTASK_SWITCHED_IN()` in `STM32FreeRTOSConfig.h` calls `gm_stack_guard_switch_in()` with the incoming task's `pxStack`): the first 32 B boundary at least 16 B above `pxStack`, so the 16 bytes FreeRTOS's check reads stay readable below it and still catch a frame that jumps over the guard | `stop=memmanage guard=<task>` |
| Own vectors | `SCB->SHCSR` `MEMFAULTENA`, `BUSFAULTENA`, `USGFAULTENA`, each at priority 0 (the reset value, written explicitly), so the kernel's critical sections never mask them | The record names the fault; HFSR FORCED only for a fault taken with interrupts disabled |

The MPU runs with `PRIVDEFENA` (the default map behind the regions; all code runs privileged, and the FreeRTOS port in use
has no MPU support of its own) and with `HFNMIENA` clear. Regions 4 to 7 are off. `gm_fault_traps_enable()` writes `VTOR`
itself before it turns the MPU on (section 4.3). The stop (`gm_failsafe_stop()`, the exception vectors, the stack-overflow
hook) turns the MPU off right after the outputs are off, before it reads a stacked frame or a name, and names the stack when
`mmfar` lies in a guard (`gm_fault_traps_guard()`).

### 4.3 Facts the design rests on

- `VTOR` is never 0. The core's `SystemInit()` (`system/STM32F4xx/system_stm32f4xx.c` in `framework-arduinoststm32`
  4.30100.0, the file the core compiles) writes `VTOR = FLASH_BASE | VECT_TAB_OFFSET` whether or not
  `USER_VECT_TAB_ADDRESS` is set; the disassembly of `controller-stm32-blackpill` stores 0x08000000 there. (The CMSIS
  template described in [firmware-update.md](firmware-update.md), chip facts, guards the write; the slot builds set the flag
  anyway.) `gm_fault_traps_enable()` writes `VTOR = g_pfnVectors` itself before it turns the MPU on, so the null guard
  depends on nothing else. VERIFIED (source, disassembly).
- Vector fetches never go through the MPU: ARMv7-M ARM (DDI 0403C, B3.5, the MPU pseudocode on page B3-37) "if
  isvectortablelookup OR isPPBaccess then // bypass MPU for these accesses". The one ordinary read of the vector table is
  FreeRTOS's `prvPortStartFirstTask()`, which loads the first stack pointer through `VTOR`; with `VTOR` at 0x08000000 that
  read is outside the guard. VERIFIED (ARM text, FreeRTOS source).
- With `HFNMIENA` clear "the MPU will be disabled when in these handlers" (HardFault, NMI, FAULTMASK; MPU_CTRL, B3-40), and
  Table B1-10 (B1-45 and B1-46) gives "lock-up cannot occur" for a MemManage on data and for MSTKERR on NMI entry with
  `HFNMIENA == 0`. VERIFIED (ARM text).
- A fault while the exception entry pushes its frame is a derived exception: the entry gives up part way (B1-21,
  "PushStack() can abandon memory accesses"), and the derived fault is taken, or escalated to HardFault if it cannot
  pre-empt (B1-34). VERIFIED (ARM text).
- No code runs from RAM: `arm-none-eabi-nm` lists no function between 0x20000000 and 0x2001FFFF, and HAL's `__RAM_FUNC`
  flash functions are not linked. The hand-over to the bootloader for an update is `NVIC_SystemReset()`
  (`gm_slots_enter_bootloader()`), and a reset turns the MPU off. VERIFIED (nm, source).
- The heap stays below the main stack guard. `heap_useNewlib_ST.c` limits `_sbrk` to
  `_estack - configISR_STACK_SIZE_WORDS * 4` once the scheduler runs, and the library sets that to
  `_estack - _Min_Stack_Size`, the guard's base. Before the scheduler the limit is the stack pointer itself ("risky!" in its
  source); the allocations made then are the first tasks' stacks, and one that reached the guard would fault at its first
  use instead of overwriting the stack. VERIFIED (source); DERIVED (the margin).

### 4.4 No lockup with the outputs on

The chip locks up only on a fault at priority -1 or -2 (B1.5.15), and it must never sit there with the outputs on.

- HardFault and NMI run with the MPU off (`HFNMIENA` clear), so no guard can fault them. Their vectors read no memory
  before they switch the main stack to `gm_fault_stack` (section 2.4).
- MemManage, BusFault and UsageFault run at priority 0 with the MPU on. A fault inside them escalates to HardFault, not
  lockup. Their vectors push nothing before they switch to `gm_fault_stack` (in `.bss`, under no guard), so a fault taken
  with the main stack at its guard still runs; the stop then drives the outputs off from flash tables and GPIO registers,
  and turns the MPU off before it reads anything else.
- With interrupts disabled (the stop itself, a few core routines), a fault escalates to HardFault, which runs with the MPU
  off.
- What remains is a fault while the record is written, after the outputs are off; the watchdog resets the chip
  (section 2.5).

### 4.5 What it costs

- Each task gives 48 to 72 B of its stack to the guard (16 check bytes, alignment, 32 B); the smallest idle margin read on
  the owner's board was 432 of 512 B (`idle`; BENCH, L-155). The main stack gives 32 B and keeps 992 B usable; the board read
  672 to 800 B free at idle (BENCH, L-155).
- Each task switch costs one call, three register writes and a `DSB`, about 15 cycles.
- The diagnostics must not read the running task's guard, so they count each stack's margin from just above its guard
  (section 8.1), and the main stack's from above the main guard.
- A stack overflow into a guard may record no `pc`: when the exception's own frame would land in the guard (MSTKERR), the
  stop leaves `pc` and `lr` at 0, and `guard` and `mmfar` say where it happened.
- A 64-bit division by zero stops the controller, like a 32-bit one, instead of giving a quiet result.

## 5. The post-mortem record and the reset cause

In every STM32 build, with no flag. Code: `fork/stm32/lib/runtime/src/gm_postmortem.cpp`, the stop in `gm_failsafe.cpp`,
and the pure rules and the line format in `gm_postmortem_logic.h` and `gm_postmortem_logic.cpp` (host test
`test/fork/test_postmortem_logic`).

### 5.1 The record

Every stop of section 2 first masks interrupts and drives the four outputs off. Only then does it write a record of 17
words into the RTC backup registers `BKP0R` to `BKP16R`: the reason, the exception number (IPSR), for an exception the PC and
LR it stacked and its EXC_RETURN, otherwise the address the stop was called from, the fault status registers (CFSR, HFSR,
MMFAR, BFAR), the stalled task, the overflowing task's name or the name of the stack whose guard a fault hit, the uptime, a
stop count, a boot count, a seen flag, a magic word and a checksum (FNV-1a). Writing it needs no heap and no kernel and runs
with interrupts still masked: register reads, register writes, and reads of a stacked frame or a task name only after
checking that they lie in RAM.

The backup registers are untouched by a system reset (the watchdog's, a software reset, NRST, a brown-out); only a
backup-domain reset clears them, which a power-off does if VBAT goes with VDD (how the BlackPill wires VBAT is UNVERIFIED;
it does not matter for the watchdog reset that follows a stop). A record counts only with the right magic and checksum, so
registers that come up as zeros or garbage report nothing. Nothing else in the application uses `BKP0R` to `BKP16R`; in the
slot builds the bootloader owns `BKP17R` to `BKP19R` ([firmware-update.md](firmware-update.md), backup registers), and a
`static_assert` keeps the record below them. A `.noinit` RAM section would also survive the watchdog reset, but the
variant's linker script has none, and the heap starts right after `.bss`.

### 5.2 At each boot

`setup()` drives the outputs off, then `gm_postmortem_boot()` reads the RCC reset flags and clears them (`RMVF`). In the slot
builds the bootloader has already read and cleared them at this reset and left them in `BKP18R` with their complement in
`BKP19R`; the application takes them from there when the pair matches, and from `RCC_CSR` otherwise. It then checks the
record: one that is not valid, or that a host saw in an earlier boot, is cleared, and nothing is reported. Otherwise this
boot is counted in it (`boots`) and a copy is kept for the report.

### 5.3 The report

A task `postmortem` (priority 0, 1 KB of stack, not checked by the task watchdog) looks every 100 ms whether a terminal has
the USB port open (DTR). Each time one opens it, the task sends the report, a line at a time, each only if the whole line fits
the transmit queue (`gm_usb_try_write()`), else again 100 ms later; nothing waits for the host. With `GM_REMOTE_LOG`, which
`controller-stm32-blackpill` sets, it also puts the whole report into the log ring the module reads over J1, each time the
module subscribes; the ring never refuses a line ([remote-log.md](remote-log.md); `gm.py log` reads it over Wi-Fi).

The first time the stop line is queued to either, the record is marked seen, and the next boot clears it. Until then every
boot reports it again, so a stop in a boot with no reader is not lost. A new stop replaces the details and counts on in
`count` while no host has seen the last one. The report is three lines for an exception, two otherwise. An example (values
illustrative):

```
[6012][I][boot] reset=iwdg,pin csr=0x24000000
[6012][E][boot] stop=busfault code=5 count=1 boots=1 upms=20007 ipsr=5
[6012][E][boot] pc=0x0800b5fa lr=0x0800b5eb exc=0xffffffed cfsr=0x00008200 hfsr=0x00000000 mmfar=0x60000000 bfar=0x60000000
```

After a clean boot: `[...][I][boot] reset=por,bor,pin csr=0x0e000000` and `[...][I][boot] stop=none`.

### 5.4 The fields

| Field | Meaning |
|---|---|
| `reset` | The reset flags of this boot: `iwdg` (the independent watchdog: after a stop, or a supervisor that stopped), `wwdg`, `software` (`NVIC_SystemReset()`, which `ESP.restart()` calls, and which also hands over to the bootloader for an update), `lowpower`, `por` (power-on), `bor` (brown-out; a power-on sets it too), `pin` (NRST; every other reset sets it too, because the chip pulls NRST low itself). `csr`: the raw bits. |
| `stop`, `code` | The reason and its number (`GM_FAULT_*` in `gm_failsafe.h`): `assert` 1, `malloc` 2, `stack-overflow` 3, `hardfault` 4, `busfault` 5, `usagefault` 6, `memmanage` 7, `nmi` 8, `error-handler` 9, `exit` 10, `task-stall` 11, `unused-vector` 12. |
| `count` | Stops recorded since a host last saw a record. Above 1: a restart loop; only the last stop's details are kept. |
| `boots` | Boots that found this record, this one included. Above 1: boots went by with no reader. |
| `upms` | Milliseconds from boot to the stop. |
| `ipsr` | The exception active at the stop: 0 in a task (a task stall, an assert or `abort()` in a task), 2 NMI, 3 HardFault, 4 MemManage, 5 BusFault, 6 UsageFault, 12 DebugMon, 14 PendSV (the stack-overflow hook runs in the context switch), 15 SysTick, 16 + n for interrupt n (for `unused-vector`, which one: the `IRQn_Type` list in `stm32f411xe.h`). |
| `task` | `task-stall` only: the task whose mark was stale (`loop`, `heater`, `tc`, `adc`, `pump`, `brew`, `steam`; `supervisor` if the supervisor task could not be created). |
| `name` | `stack-overflow` only: the first 8 characters of the task's name. |
| `guard` | An exception that hit a stack guard (section 4.2): the first 8 characters of the running task's name, or `msp` for the main stack. Absent otherwise. |
| `at` | Not an exception: the return address of the call into the stop, just after the assert, `Error_Handler`, hook or watchdog check. `arm-none-eabi-addr2line -f -C -e .pio/build/<env>/firmware.elf <address>` gives the function and line; use the ELF of the build that ran. |
| `pc`, `lr` | Exceptions: the PC and LR the exception stacked. For a precise fault `pc` is the faulting instruction; for an imprecise bus fault (CFSR bit 10) it is later. 0 if the stack pointer did not point into RAM, or if the exception could not push its frame (CFSR bit 4 MSTKERR or bit 12 STKERR: a stack at its guard), so a stack overflow into a guard may have no `pc`; `guard` and `mmfar` say where. |
| `exc` | EXC_RETURN: `0xfffffffd` or `0xffffffed` the fault came from a task (process stack; `e` with an FPU frame), `0xfffffff9` or `0xffffffe9` from an interrupt or from before the scheduler (main stack), `0xfffffff1` or `0xffffffe1` from inside another exception. |
| `cfsr`, `hfsr`, `mmfar`, `bfar` | The fault status registers at the stop (ARMv7-M). For a bus fault: CFSR bit 9 PRECISERR and bit 15 BFARVALID. For a usage fault: bit 16 UNDEFINSTR, bit 25 DIVBYZERO. For a memory-management fault: bit 0 IACCVIOL (a fetch the MPU refused), bit 1 DACCVIOL and bit 7 MMARVALID (a load or store it refused, at `mmfar`), bit 4 MSTKERR (the exception's frame could not be pushed). HFSR bit 30 FORCED: a fault escalated to HardFault. MemManage, BusFault and UsageFault each have their own vector, so FORCED means a fault that could not be taken through it: with interrupts disabled, or inside a fault handler. `mmfar` and `bfar` mean something only with their VALID bit set. For a call into the stop they are whatever the last fault left (normally 0). |

### 5.5 Reading it

Keep a reader on the USB port and log it to a file: `fork/scripts/bench/stm32_log.py`, which never stops draining the port
and reopens it after every reset, or `python -m platformio device monitor`, which also reopens it. With `GM_REMOTE_LOG` on
both boards the report also reaches the module's copy of the log (`gm.py log`, `fork/scripts/bench/remote_log.py`). After any
restart the report is the first thing after the port reopens:

- `reset=iwdg,pin` and a `stop=` line: the fail-safe stopped; the reset is its own. Look up `pc` or `at` with `addr2line`.
- `reset=iwdg,pin` and `stop=none`: the watchdog reset the chip without a stop. The supervisor stopped running, or the chip
  locked up inside a fault handler before it could write the record.
- `reset=software,pin`: the firmware restarted itself (for example the hand-over to the bootloader for an update).
- `reset=por,bor,pin` and `stop=none`: power-on. `count` above 1 at any time: a restart loop.

### 5.6 Limits

- A stop before `setup()` has started the watchdog is recorded; when the chip resets depends on the build (section 2.5).
- A power-off may lose the record (VBAT wiring UNVERIFIED, section 5.1).
- The report goes only to a terminal that opens the port, or to the module when it subscribes. A host that has the port open
  but does not read gets nothing new, and the record is marked seen once its line is queued, not once it is read.

## 6. The zero-cross watchdog of the pump's gate

### 6.1 The gap it closes

Upstream has the same gap (VERIFIED from source, L-196).

- GaggiMate's PSM library (`gaggimate/PSM.Library`, read at `ae3718c`; a git dependency of
  `lib/GaggiMateController/library.json` with no pinned commit) writes the pump's gate, PA1, only in the zero-cross
  interrupt: at a deciding edge `calculateSkip()` calls `updateControl()`, which writes the pin; `set()` only stores the
  level. With the divider of 2 (about 100 edges a second at 50 Hz, L-180) it decides at every second edge, and the gate keeps
  its level for the whole 20 ms mains cycle.
- PA1 lights the LED of OK2, a MOC3021M random-phase optotriac, through R1 (470 R), and OK2 fires TR1, a Z0107MN triac
  (L-011, [the board](../hardware/gaggiuino-v3-board.md)). While the LED is lit the optotriac fires the triac again whenever
  its current falls, so a gate left high runs the pump at full power on every cycle.
- If the edges stop while the gate is high and mains still reaches the triac (OK1 or one of its resistors failed, an open
  joint on PA0), no ordinary stop would lower the pin: `DimmedPump::setPower(0)` from Standby or the end of a shot,
  `stopOutputs()` (the link-loss stop, the start of an update) and `thermalRunawayShutdown()` each only store level 0 for an
  edge that never comes. Only the fail-safe stop and a reset write the pin directly, and no task stalls, so the task
  watchdog does not fire.
- Gaggiuino's PSM (`banoz/PSM.Library`, branch `feature/timer` at `8a920d6`, which `gg-legacy`'s `platformio.ini` uses)
  restarted a hardware timer (TIM9, interrupt priority 0) at every edge and forced the gate low when it ran out: 6 ms at
  50 Hz, 5 ms at 60 Hz (`getCPS()` in `gg-legacy:src/peripherals/pump.cpp` calls `initTimer(cps > 110 ? 5000 : 6000)` after
  setting the divider). Every edge of a cycle that fires raised the gate again. With no edges the gate was low within 6 ms.
  The swap to GaggiMate lost that.

### 6.2 Options weighed

| Option | Gate high with no edges, at most | Normal pump drive | Notes |
|---|---|---|---|
| (a) Gaggiuino's timer: end every gate pulse 5 or 6 ms after its edge | 6 ms | Changes: 6 ms pulses where the gate is now held for the whole cycle | Ran on this board under Gaggiuino. Needs a fork of PSM, or a timer outside it that races PSM's writes. Before shortening the pulse, the triac's latching margin with the pump's inductive, half-wave load would have to be worked out. |
| (b) A zero-cross watchdog: a missing-pulse detector that cuts the gate and raises a fault when no edge came for 25 ms | 27 ms | Unchanged: while edges come, it never touches the gate | Standard missing-pulse detection. Needs no change to PSM: its weak `onPSMInterrupt()` hook and its `_thePSM` pointer are public. |
| (c) Both | 6 ms | As (a) | (a)'s change, for about 20 ms less, about one stroke of the pump. |

**Chosen: (b).** It leaves the drive the owner uses every day exactly as it is, needs no fork of PSM, and bounds an
uncontrolled gate to 27 ms, at most two strokes of the vibratory pump, where there was no bound before. It shortens no
pulse, so the triac's latching current does not come into it.

### 6.3 How it works

The rules are a pure header with host tests, `fork/stm32/lib/runtime/src/gm_zero_cross_logic.h`;
`fork/stm32/lib/runtime/src/gm_zero_cross.cpp` runs them, and `gm_zero_cross.h` is the interface. STM32 builds only
(`GM_PLATFORM_STM32`).

- **Edge.** `onPSMInterrupt()`, defined strong here (PSM's own is weak and empty), runs at every edge PSM accepts, after its
  4 ms debounce and before it decides. It records the time and, once a fault is latched, sets PSM's level to 0, so that the
  decision that follows leaves the gate off.
- **Tick.** `vApplicationTickHook()` (the STM32duino FreeRTOS defaults set `configUSE_TICK_HOOK` to 1, and the library's own
  hook is weak and empty) runs the check every millisecond, also while the scheduler is suspended. It reads PA1's output
  data register and drives the pin low with one write to the port's reset register.
- **Lost.** An edge has been seen since boot and none came for more than 25 ms (`EDGE_TIMEOUT_MS`). That is two edges in a
  row missing at 50 Hz; at 60 Hz two or three, since the third is due at exactly 25 ms. One missing edge never trips it.
  With the tick's 1 ms steps the gate is cut 26 to 27 ms after the last edge. Lost stays set until the next edge, so the
  clock's wrap after 49.7 days cannot make an old edge look recent.
- **Cut.** A tick that finds the gate high while lost, before any edge was seen, or after a fault, drives it low.
- **Fault.** Raised once, and latched until a restart, when the gate was high while lost or before any edge, or when the
  pump is asked to run (a PSM level above 0) while lost after mains had been seen, that is two edges no more than 25 ms
  apart. The second case catches a detector that died while the machine was idle, at the next shot, and a shot at part
  power whose gate happened to be low when the edges stopped.
- **Before mains is seen** (no mains at boot, as on the bench, L-172): asking for the pump changes nothing and raises no
  fault, because PSM cannot raise the gate without an edge. A single stray edge is not mains: the BlackPill sim gives one as
  PSM sets up PA0 and attaches its interrupt, and noise could on the bench. Mains that comes on later arms the watchdog at
  its second edge.
- **Off commands.** `DimmedPump` holds its PSM as a `zero_cross::WatchedPsm`, whose `set()` hides PSM's and records whether
  the level is above 0 (the watchdog's demand). `DimmedPump::setPower()` then calls `cutGateIfOff()`: with level 0 the gate
  goes low at once, not at the next edge. That covers the module's Standby and the end of a process (power 0),
  `stopOutputs()` (the link-loss stop, the start of an update, `GmControllerHooks::enterUpdate()`, the pressure sensor error, the latch
  hold, `zeroCrossShutdown()`) and `thermalRunawayShutdown()`. The zeros of the pressure and flow control (`updatePower()`)
  and of the stale-pressure hold still take effect at the next edge, so regulation is unchanged.
- **Report.** The loop task (`GmControllerHooks::loopPass()`) takes the fault after each pass, logs what the watchdog saw (for
  example `[ZeroCross] No zero-cross edge for 26 ms with the gate high and the pump on: gate held off until restart`, or
  `Gate high before any zero-cross edge: ...`), and calls `GmControllerHooks::zeroCrossShutdown()`. It runs there and not
  in the tick interrupt because it logs and sends over J1.

### 6.4 After a fault

The fault is latched until the controller restarts, like the thermal fault:

- The gate stays off: each edge zeroes PSM's level before PSM decides, and a tick that still finds the gate high cuts it.
- `zeroCrossShutdown()` runs `stopOutputs()` (heater, pump, valve and SSR2 off), sets `errorState` to
  `ERROR_CODE_ZERO_CROSS` (64) in one compare-and-set (`latch_hold::latchUnlessLatched()`) and sends it, and logs
  `Zero-cross lost with the pump on: heater, pump and valve off until a restart`. While it is set the controller ignores
  boiler, pump, valve and autotune commands and sends the code again whenever the link comes up. A thermal fault already
  latched stays the one reported (only `stopOutputs()` runs); a thermal fault that comes later replaces it, as it replaces
  any error.
- The module ends the process, goes to Standby and shows "Pump zero-cross lost, restart..." (section 1.1).
  `gm.py status` shows `error=64`. A restart of the machine clears it.
- **Why latched.** On this board the controller and the zero-cross detector run from the same mains (the IRM-10-5 feeds the
  board), so edges that stop while the controller runs mean either a failed detector or a mains break shorter than the power
  supply's hold-up. The first needs a person; the second spoils the shot anyway, and a restart clears it. Without the latch,
  a detector that fails now and then would make the pump stutter with no message.
- **Why the heater too.** The module goes to Standby on any error, which turns the heater off anyway; the thermal fault does
  the same.
- A slot build on trial is not confirmed while an error is set (`slotConfirmReady()`), so a zero-cross fault in a new
  build's first minute leaves it unconfirmed, as a thermal fault would.

### 6.5 Contexts and cost

The edge hook runs in the zero-cross interrupt (EXTI0, priority 6). The tick hook runs in SysTick, which FreeRTOS's
`xPortSysTickHandler()` enters with BASEPRI at the syscall ceiling (5); the hook raises it again itself, in case that
changes. So no edge can interleave with a tick check. Tasks write the demand with one store and take the fault inside
`taskENTER_CRITICAL()`. `cutGateIfOff()` runs after PSM's level is 0, so an edge that comes in between also leaves the gate
low.

The tick hook costs a few dozen cycles every millisecond; at its last measurement it was 252 B of code, and its frame added
32 B to the main stack's use during a tick.

**If PSM changes.** PSM is not pinned. If it stopped calling `onPSMInterrupt()`, the watchdog would see no edge, and the
first gate PSM raised would be cut at the next tick and reported: no pump and error 64, not a pump left on. The sim test
would fail at its first pump run.

### 6.6 What it does not cover

- Edges at the wrong time, or noise edges: PSM's 4 ms debounce is the only filter (R-04, closed as not a hazard in the [hazard log](../safety/hazard-log.md#former-risk-entries)).
- A gate path stuck on in hardware (a shorted optotriac or triac): no firmware can switch that off.
- The detector failing while mains stays on cannot be staged in the sim: its plant takes the pump's power away with the
  zero-cross. The firmware sees the same thing either way, no more edges with the gate high.

## 7. The heater-rise check and the latch hold

### 7.1 Why

The boiler cut-offs (section 1.1) stop the heater on a filtered reading above 170 C and on failing reads, but nothing
checks that the boiler warms while the heater runs. A thermocouple that has come off the boiler, or whose wires have shorted
together away from the tip, reads a valid room temperature: the PID holds 100 %, and nothing stops the heater before
the resettable cutout and the thermal fuse (both about 180 C) or the module's standby timeout (15 minutes by default, and it can be off). Upstream and
Gaggiuino have the same gap. The heater-rise check (T-77, [#169](https://github.com/pvyleta/gaggimate/issues/169)) was
built to close it, in the way 3D-printer firmware does (Marlin's heating watch), and is on (section 7.2).

### 7.2 On, after a time off

The owner switched the check off on 2026-12-09 ([ADR 26](../adr/0026-the-heater-rise-check-is-off.md)) and on again on
2026-12-12 ([ADR 43](../adr/0043-the-heater-rise-check-is-on.md)), with a window from the autotune and its own error
(#352). It has been on the machine in daily use since 2026-12-13 (UNVERIFIED: from the install's report, with no log
line kept), with no run of its own: the owner closed that on 2026-12-24 (T-93,
[#431](https://github.com/pvyleta/gaggimate/issues/431), [lab notebook](../lab-notebook/2026-12-24.md)). `controller-stm32-blackpill` and its slot builds set both
`GM_HEATER_RISE_GUARD`, which calls the check from the loop task, and `GM_HEATER_RISE_TRIP`, which lets it stop the
heater; the latch hold (section 7.3) is in every STM32 build without either. A build with the trip but without the guard
does not compile (`#error` in `fork/stm32/app/gm_controller_hooks.cpp`). A build with the guard alone, as those from T-95
up to ADR 43 were, logs once at start-up `Heater rise check is off in this build (T-95): a boiler reading that does not
rise stops nothing`, so that nobody reads a quiet log as a boiler that was watched. `fork/sim-stm32/tests/heater_rise.robot`
shows the trip on the real image. Which build the machine runs is in the docs' [README](../README.md).

### 7.3 The latch hold

The boiler, pump, relay and autotune handlers run on the link's dispatch task (`GmDispatch`), at the same priority as
the loop and sensor tasks, with time slicing. One that has passed its `errorState` check can be switched out before it
applies its command. If a stop sets the error in that gap (the over-temperature on the thermocouple task; the zero-cross
fault, the pressure sensor error or the heater-rise check on the loop task), the command lands after the stop and turns
the heater, pump or valve back on. `thermalRunawayShutdown()` returns at once while the error is latched, and every
later command is refused, so nothing would undo it (DERIVED from the code; upstream has the same window for its own
trips). The pressure sensor error has the same window: a pump power command lands after its stop, `DimmedPump` does not
hold a power command for a stale reading, and the module's own Standby command is refused while the error stands.

So `GmControllerHooks::loopPass()`, on the loop task after each `loop()`, first calls `holdLatch()`, in every STM32
build: on every loop pass while `errorState` is `ERROR_CODE_RUNAWAY` (4), `ERROR_CODE_ZERO_CROSS` (64),
`ERROR_CODE_HEATER_RISE` (65) or `ERROR_CODE_PRESSURE_SENSOR` (66), a setpoint above 0 or an autotune on either boiler, pump power above 0, a pressure
or flow target of the pump (which `DimmedPump` holds at power 0 while the reading is stale, and would run on once
samples come again), or an open brew, refill or hot-water valve is stopped again with `stopOutputs()`, with the log line `Output back on while error
<code> refuses commands: stopping heater, pump and valve again`. No command gets past the error check once the error is
set, so this closes the window within one loop pass, about 250 ms. Stopping again while 66 stands does not keep it from
clearing: it clears on pressure samples alone (`gm_pressure_guard_logic.h`), and only on the loop task, so it cannot
clear between the hold's read and its stop. `ERROR_CODE_TIMEOUT` (5) is not held: while the link stays lost, `loop()`
calls `handlePingTimeout()`, which stops the outputs on every pass itself, and the module's next message clears the
error before its command is applied. The pure parts are in `LatchHold.h`: which errors (`isHeld()`), which outputs count
(`outputsOf()`) and the decision (`outputsBackOnWhileLatched()`), host-tested in `test/fork/test_latch_hold`; no sim
test stages the race (`fork/sim-stm32/README.md`).

The alternatives were weaker or touched upstream's code. Letting each later trip stop the outputs again would close the
window only at the next trip (up to 45 s for the heater-rise check) and needs lines inside the stock `thermalRunawayShutdown()`.
Re-checking `errorState` in every handler, or a critical section around each, needs lines in upstream's handlers too.

### 7.4 The check as built

The decision is `heater_rise_guard::Guard` in `fork/stm32/lib/runtime/src/HeaterRiseGuard.h`, pure, with the
host test `test/fork/test_heater_rise_guard`. With `GM_HEATER_RISE_TRIP`, `GmControllerHooks::checkHeaterRise()`
(`fork/stm32/app/gm_controller_hooks.cpp`) feeds it after the latch hold, about every 250 ms: the brew
boiler's filtered reading (`brewTemperature->read()`), `Heater::getDutyCycle()`, whether the heater is on (a setpoint above
0 or an autotune: the output keeps its last value in Standby) and whether water is drawn (pump power
above 0). It watches the brew boiler only. On a trip it logs `Heater runaway: output ...% for ... s, reading ...,
lowest ..., from ..., needs +3 C. Thermocouple off the boiler?` and calls `GmControllerHooks::heaterRiseShutdown()`:
heater, pump and valve off, `ERROR_CODE_HEATER_RISE` (65) latched until the controller restarts with
`latch_hold::latchUnlessLatched()` (an over-temperature or zero-cross fault latched first stays the one reported), and
sent to the module, which shows "Boiler not heating, check thermocouple" and goes to Standby. The latch hold (7.3) holds
it like 4 and 64. The existing cut-offs, their thresholds and the tasks they run on are unchanged.

The window comes from the module. The PID autotune measures the brew boiler's step response at full power (`Autotune`'s
dead time, lag and steepest rise), and the controller sends it with the gains (`AutotuneResult` fields 5 to 7). The module
keeps it in the setting `boilerStep` and sends it with the heater gains at every connect and after each autotune
(`HeaterSettings` fields 10 to 12), and `GmControllerHooks::boilerStepResponse()` sets the window from it
(`heater_rise_guard::windowMsFor()`), with the log line `Heater rise window ... s (boiler delay ..., lag ..., rise ...)`
when it changes. An autotune result without a step response clears the stored one, since it no longer belongs to the gains.

### 7.5 The rule and its numbers

While all of these hold, the reading has to rise 3 C above its lowest value in the window within the window. Each time it
does, a new window starts from the current reading; a sample where one of them does not hold closes the window.

- The heater is on and its output is 80 % or more (`kHighOutputPercent`).
- The pump has no power.
- The reading is above 0 C and below 95 C (`kCeilingC`).

The window, for a step response with dead time L, lag T and steepest rise k (C/s): L + 3 x 3 C / k, at least 1.3 x L + 2 x T,
and clamped to 10 to 45 s (`windowMsFor()`). Without a step response it is 45 s. Before an autotune, the module sends
the selected machine profile's step response, which gives 35 s for the small, fast boilers
([ADR 44](../adr/0044-machine-profiles-bring-a-heater-rise-window.md), `fork/display/ProfileBoilerStep.h`). The owner chose the rule
([ADR 43](../adr/0043-the-heater-rise-check-is-on.md)); the numbers below come from this machine's boiler (L-167) and a
model of it in the host test.

While the heater autotunes, the window is 45 s whatever is stored (`windowInForceMs()`). A stored window that is too short
for the boiler trips every cold heat-up, and only a new autotune replaces it; under that window the new one would trip in
its own power step. The check itself keeps running, and the autotune keeps its own stop above 125 C and its timeout.

A window that short comes from an autotune on a boiler that is not at rest (#429). Heat from the 2 to 15 s before it, or
cold water from a flush of 20 s or more, reaches the sensor during the power step and reads as the reaction: in the
model of this boiler the dead time then comes out at 1 to 6 s and the window near 10 s. So the module
(`GM_AUTOTUNE_REST`, `fork/display/AutotuneRest.h`) sends the autotune only once heater and pump have read 0 for 60 s,
the dead time plus five lags of the slowest boiler known here (14 s and 8.5 s, ADR 44). Until then it is in Standby and
shows as autotuning. A mode change (the web UI's Cancel on the Calibration tab is one), a controller error or a link
loss drops a waiting autotune, and it gives up after 2 minutes. Once it runs, no mode change from the web UI is accepted
until it ends. In the models (`test_autotune_rest`) the dead time after the wait is within 2 s of the one from rest.
Host-tested, not run on the machine.

| Number | Why |
|---|---|
| 80 % | A sensor off the boiler reads tens of degrees below the setpoint, so the PID saturates (with Kp 30 per C, 100 % at 33 C below). Holding brew temperature takes about 7 %. A lower threshold catches no more faults, since the fault always drives the output to 100 %; at 80 % the boiler still warms at four fifths of its full rate, which the window's margin covers. |
| The window | The rise term gives the boiler three times the time 3 C takes at its full-power rate after its dead time; the floor covers the time the reading needs to follow the boiler at all, with 30 % on the dead time. 10 s covers the 0.25 C steps, the filter and the 250 ms between samples, which cost the same on any machine. On this machine the autotune measured 9 s, 4.6 s and 1.48 C/s (T-27), which gives 20.9 s (the floor). In the host test's model of this boiler normal use opens no window longer than 16 s; in its slow version (0.8 C/s, 12 s of dead time, the PID heat-up of L-167) no window runs past 20.5 s, so this machine's window is tight there. From rest, the autotune's identification errs long on the dead time and low on the rate (`test_heater_autotune`), both towards a longer window. On a boiler that was just heated or drew cold water it errs short on the dead time, so the module waits first (below). |
| 45 s at most | A longer window lets a boiler that the sensor cannot see heat for longer. In the measured model a sensor that comes off at brew temperature trips with the boiler near 132 C with this machine's 20.9 s window and near 164 C with 45 s, about 15 C below this machine's fuse (180 C, Q-16); 60 s would give about 185 C. |
| 3 C | Rather than 2 C, so that the 0.25 C steps and noise cannot fake a rise, and a sensor hanging in the warm air next to the boiler has to keep climbing to hold the heater on. |
| Pump off | A flush at about 6 ml/s takes more heat than the 1,360 W heater gives, so the reading falls at full output for as long as it runs; shots and hot water (Water mode runs the pump) are the same. Without the pump no water flows, whatever the brew valve does. |
| Below 95 C | Above boiling the boiler loses heat as steam through the manual steam valve, which the controller cannot see; while steaming the reading falls, or settles at full output. The thermocouple sits on the boiler body, which the heater warms first, so it reads above the water; here about 8 C above it at brew temperature (the owner's offset). 95 C keeps the check 5 C below boiling. Brew temperature here is 101 C raw, so the check is off once the boiler is up to temperature, and a sensor that comes off soon reads below 95 C. |
| From the lowest reading | After a shot the reading can go on falling for the dead time while the cold water reaches the sensor. |

### 7.6 Alternatives weighed

1. Marlin's two checks as they are. Its heating watch (after a setpoint increase, a rise of a few degrees within a period)
   is the check here, but armed by the output, not by a setpoint change: started only by a setpoint change it misses a
   sensor that comes off a boiler already at temperature. Marlin's second check (more than a few degrees below the target
   for longer than a period, once the target was reached) trips on every long shot, flush and steaming session.
2. An energy balance: compare the rise with the heat put in and require part of it. It would also catch a sensor that still
   sees part of the heat, but it needs the heater's wattage and the boiler's heat capacity for each machine, and the heat
   lost to water and steam, which the controller does not measure. A wrong value stops the machine in normal use.
3. A limit on the time at full output: simple, but steaming or shots back to back run at full output for minutes, so it
   would have to be long, and the stop would come minutes late.
4. Holding the check off when there is no mains (the zero-cross count), so that it stays quiet on the bench: the count is
   taken once at boot (`DimmedPump::setup()`), a boot without mains followed by mains has been seen (L-172), and a dead
   zero-cross circuit would switch the check off for good.
5. On the module: it sees the same readings, but its stop would depend on the link and on the module running.

### 7.7 What it cannot see

A reading that rises with the heater, only too little or offset: a thermocouple resting loosely on the boiler, a short close
to it, an amplifier with a large offset ([R-26](../safety/hazard-log.md#h-02-the-boiler-overheats-while-its-reading-looks-normal)). The resettable cutout and the thermal fuse
(both about 180 C, [hazard log](../safety/hazard-log.md#the-layers)) are the last stops for those.

### 7.8 Off mains

With the check on, the machine unplugged and the BlackPill on USB or ST-Link power, the heater output warms nothing, so Brew
trips the check one window (without an autotune 35 s for the profiles of ADR 44, otherwise 45 s) after the heater goes to full. That is the check working, not a fault of the build; for benches
off mains keep the machine in Standby. A trial image that trips it before its 60 s confirm stays unconfirmed for that boot
(`slotConfirmReady()` needs no error); a power-off is not counted as a failed trial, so it confirms at the next boot on
mains ([firmware-update.md](firmware-update.md), failure cases).

## 8. Bring-up diagnostics

Built only with `-DGM_STM32_DIAG`, which `env:controller-stm32-blackpill` sets, and with it the slot builds; the stock
`controller` and the display envs never see it. Delete the flag from the env to build without it. One task, `diag`, writes
a record every 10 s (`GM_DIAG_PERIOD_MS`) while a reader exists: a terminal with the USB port open, or, with `GM_REMOTE_LOG`,
the module subscribed to the controller's log, whose ring gets every line too. With no reader it writes nothing. Thresholds
below are DERIVED from the source unless marked BENCH; idle values were read on the owner's board on 2026-12-06 (T-12,
L-155). Capture the USB log with a reader that never stops draining the port, such as `fork/scripts/bench/stm32_log.py`, so
that no line is lost to a full queue (L-149); a reader that stops costs lines, not control.

### 8.1 It must not slow the controller

Code: `fork/stm32/lib/runtime/src/gm_diag.cpp`, with the pure parts in `gm_diag_logic.h` (host test
`test/fork/test_diag_logic`).

- The task runs at priority 0, below every control task (all priority 1 or higher), and is not in the task watchdog's list.
  It runs only when no control task is ready and is preempted at once by any that becomes ready.
- It never waits for USB. A line is written only if the transmit queue (4 packets of 64 B, 255 bytes usable) has room for
  all of it (lines are at most 110 bytes), and the room check and the write run in one critical section
  (`gm_usb_try_write()`, shared with `gm_log`; a few microseconds per line, DERIVED, 7 or 8 lines per record), so no other
  task can take the room in between and `USBSerial::write()` never reaches its spin loop. With no room it sleeps 3 ticks and
  retries, at most 4 times, then drops the line and counts it (`drop`).
- It takes no lock a control task needs. The ADC counters are plain relaxed atomics, one writer each. The task watchdog's
  marks it only reads, as the supervisor does: every 10 ms (`GM_DIAG_SAMPLE_MS`) it copies them and keeps the oldest age of
  each (`MarkAges` in `gm_diag_logic.h`), which is the `gap` record. A stack's margin is read on a handle noted when the task was created (`gm_xTaskCreate` in
  `fork/stm32/lib/compat/src/esp_compat.h` calls `gm_diag_register_task()`, so no task-creating code was edited): it takes
  the stack's base from `vTaskGetInfo()` and counts the fill bytes still untouched from just above the task's guard. That
  takes no lock and is preemptible; for all stacks together it is about 1.5 ms of CPU per record (DERIVED: about 30 KB at
  5 cycles a byte at 100 MHz). `uxTaskGetStackHighWaterMark()` is not used: it reads a stack from `pxStack` up and would read
  the running task's guard. `uxTaskGetSystemState()` is not used either: it measures every stack with the scheduler
  suspended.
- The heap reading takes newlib's malloc lock, which is `vTaskSuspendAll()` here, for one walk of the free list (tens of
  microseconds, DERIVED from the disassembly of `_mallinfo_r`) and one `sbrk(0)`.
- The main stack is painted with a pattern once, as the task's first act, with interrupts masked for about 2 us, and only
  in thread mode on the process stack, when none of it is live. That is within milliseconds of the scheduler starting,
  before a USB host can start enumerating (it waits 100 ms), so the margin covers enumeration, the deepest interrupt use.
- Cost to the watched tasks: none to `gm_task_alive()`. The samples wake the diagnostics task 100 times a second, at the
  lowest priority, for seven loads and compares and a task switch each, a few microseconds (DERIVED). The ADC task gains one clock
  read and a look at its timer's deadline per wake-up (`gm_diag_adc_woke()`, about 1 us, so about 0.1 % of the CPU at 1000
  wake-ups a second) and the counter updates, so the lateness it measures includes about 1 us of its own.

### 8.2 Format

Every line is `[ms][I][diag] <record> key=value ...`, one record type per line; `grep "\[diag\]"` keeps them. Example of
the shape (invented numbers, not a measurement):

```
[10312][I][diag] sys n=1 up=10 msp=808 tasks=15 drop=0 ldrop=0
[10330][I][diag] heap free=41240 total=105584 min=41240 untouched=41200
[10345][I][diag] adc conv=500 wake=1000 late=0 maxlate=125 stall=0 err=0
[10361][I][diag] gap loop=258/258 heater=12/14 tc=253/254 adc=4/6 pump=18/19 brew=101/101 steam=101/101
[10377][I][diag] stk loop=5972/8192 taskwdt=520/768 diag=1380/2048
[10396][I][diag] stk Max31855Th=2216/3072 ADSAdc=2064/3072 Heater=2380/3072
...
```

### 8.3 Fields

"Problem" values are starting points from the code (DERIVED); change them as real logs come in.

| Record, field | Meaning | Normal | Problem |
|---|---|---|---|
| `sys n` | Record number, from 1 | Rises by 1 | A jump: a record was lost (no reader, or `drop`) |
| `sys up` | Seconds since boot | Rises by about 10 | It goes back: the chip reset (watchdog stop, a fault, power) |
| `sys msp` | Bytes of the 1 KB main (interrupt) stack never used since the `diag` task started, a few ms after the scheduler, counted above its 32 B guard (section 4.2). 992 is a stack nobody has touched | Several hundred; 672 to 800 at idle (BENCH, L-155) | Under 256. 0: the stack reached its guard; one more push faults and stops the controller |
| `sys tasks` | Tasks in the kernel | 15 (V3 config): `loop`, `taskwdt`, `diag`, `postmortem`, `esp_timer`, thermocouple, ADC, heater, pump, two switches, the link's pump task, dispatch, idle, timer (DERIVED; BENCH, L-155) | Fewer `stk` entries than `tasks`: a task was created without the shim |
| `sys drop` | Diagnostic lines dropped since boot because the USB queue had no room | 0 | Growing: the host drains slowly or not at all. The numbers are fine, lines are missing (L-149) |
| `sys ldrop` | Log lines (`gm_log`, any task) dropped since boot because the USB queue had no room. Lines skipped because no terminal was open are not counted | 0 | Growing: the host drains slowly or not at all, or a task logs in bursts. The `S` dump is paced and counts here only past its 2 KB backlog (several `S` in a row). Control is unaffected, log lines are missing |
| `sys lost` | Present only if tasks were created beyond the 16 the list holds (`kMaxTasks`) | Absent | Present: raise `kMaxTasks` |
| `heap free` | Free heap now: free blocks inside newlib's arena plus the part never taken from RAM (`xPortGetFreeHeapSize()`) | 41.2 to 41.4 KB at idle in the build of 2026-12-06 (BENCH, L-155) | Falling by more than a few hundred bytes between records while the machine idles: a leak |
| `heap total` | Bytes the heap may use: from the end of `.bss` to 1 KB below the top of RAM (`TotalHeapSize`). It shrinks as `.bss` grows | 105,584 in the build of 2026-12-06 (BENCH, L-155) | |
| `heap min` | Smallest `free` seen in any record so far | Close to `free` | |
| `heap untouched` | Bytes at the top of the heap that newlib has never taken from RAM. It only shrinks. The true low-water mark of `free` lies between `untouched` and `min` | Tens of KB; 41.2 KB at idle (BENCH, L-155) | Under 8 KB: look; under 4 KB: problem. A failed allocation stops the controller (section 2.1), so running out shows as a reset |
| `adc conv` | ADC samples delivered per second over the interval (the first record averages since boot) | 500 (`adcRates = {500, 0, 0, 0}` in the V3 config; BENCH, L-155) | Under 490, or over 505 |
| `adc wake` | Timer wake-ups of the ADC task per second: one at each deadline to request a sample, one 1.4 ms later to read it | About 1000 (BENCH, L-155) | Well above 1000: reads often not ready at 1.4 ms and retried after 100 us (wrong data rate or a slow chip) |
| `adc late` | Wake-ups in the interval more than 1000 us after the deadline of the timer that caused them (`GM_DIAG_LATE_WAKE_US`). The ADC task has the priority of the other control tasks, so a wake-up can wait for the next 1 ms tick | 0 at idle (BENCH, L-155); not yet read during a brew | More than about 5 % of `wake`: find what holds the CPU (compare `gap`) |
| `adc maxlate` | Longest such lateness in the interval, microseconds | Under 2000 (the period is 2000, with 600 of slack after the 1.4 ms conversion); 33 to 125 at idle (BENCH, L-155) | 5000 or more: look. 10000 or more is a stall |
| `adc stall` | Since boot, samples 10 ms or more behind schedule, resynchronised (`missed` in the ADC task's own log) | 0 after start-up; the board showed 1 or 2 in every boot, all before the 15 s record, none after (BENCH, L-155) | Rising after start-up: a hole of 10 ms or more in the pressure data |
| `adc err` | Since boot, I2C and ADC read errors (`errors` in that log) | 0 | Growing: bus or chip trouble. `stall` and `err` are added by the ADC task at its own 10 s report, so they lag up to 10 s and can step by two intervals at once |
| `gap <task>=w/b` | For each task the watchdog checks (`loop`, `heater`, `tc`, `adc`, `pump`, `brew`, `steam`): the oldest its mark was seen, in ms, in the interval (`w`) and since boot (`b`). That is the age the supervisor compares with the timeout (2000, 2000, 1000, 2000, 1000, 2000, 2000), and the longest time between two marks to within the 10 ms between samples, so a gap shorter than 10 ms reads short. A record that outgrows a line's 108 characters of text (`kMaxText`) goes on in a second `gap` line | About 255, 12, 252, 4, 18, 101, 101 (DERIVED from the pass lengths in section 3.1); 249, 10, 249, 3, 17 for the first five at idle (BENCH, L-155) | `b` above half the timeout (1000, 1000, 500, 1000, 500, 1000, 1000): the margin is gone. Heater: an autotune marks once per control cycle of up to 999 ms, which is normal then |
| `stk <task>=f/s` | Least stack ever free (`f`) and the stack's size (`s`), bytes. FreeRTOS fills a stack with a byte pattern; the diagnostics count what is still untouched from just above the task's guard (section 4.2), so `f` is what the task can still use, and as good as the code paths that have run. The 48 to 72 B below that (FreeRTOS's check bytes, alignment, the guard) are in `s` but never in `f` | Idle values for every task: L-155 | `f` under 256: problem; under 512: caution. An overflow stops the controller at the guard, or at the next task switch if a frame jumps over it (check method 2) |

### 8.4 Stack labels

Task labels in `stk` are the name up to `::`, at most 10 characters: `loop` (8192), `taskwdt` (768), `diag` (2048),
`postmortem` (1024), `Max31855Th`, `ADSAdc`, `Heater`, `DimmedPump`, `DigitalInp` (two entries) (3072 each), `esp_timer`
(1024), `GaggiMateS` (4096), `GmDispatch` (6144), `idle` (512) and `timer` (1024). The sizes of `idle` and `timer` are the
FreeRTOS defaults, derived from `_Min_Stack_Size` (DERIVED); the others are the sizes the code asks for.

### 8.5 Reading them

Run the machine through a boot, a long idle, a brew, a steam, an autotune if the owner wants one, and a link loss before
trusting any `stk` or `gap` figure: they are maxima over the paths that ran. Size a stack to its used amount (`s - f`) plus
half again, and never less than that plus 512 B ([R-16](../safety/hazard-log.md#h-13-the-controllers-firmware-faults-or-hangs)). `adc late` and `maxlate` have no
known normal under load yet: write down the values during a brew in the
[lab notebook](../lab-notebook/README.md).

### 8.6 Limits

The diagnostics see only what the timers allow: `msp` starts a few milliseconds after the scheduler, `gap` comes from
samples 10 ms apart, so it can read up to 10 ms short of the longest gap (more while busier tasks hold the diagnostics off), and a stack margin counts bytes that still hold the fill pattern (a deep frame that never wrote its whole span
can hide). `conv`, `wake` and `late` come from the ADC task's own view of its timer, not from a scope. With no reader nothing
is logged, but the counters and maxima keep accumulating, so the first record after a reader appears covers the whole gap.

## 9. Testing

### 9.1 Host tests

`python -m platformio test -e native` runs them (`test/fork/`).

| Test | What it covers |
|---|---|
| `test_task_watchdog` | The supervisor's rules, start-up included, and that each timeout is at least twice the task's longest pass. Each switch task dead while the other runs is caught within its timeout, and the switch timeouts are no longer than the loop's |
| `test_heater_autotune` | The production `Heater.cpp`, `Autotune.cpp` and `SimplePID.cpp` with a fake clock: with a flat sensor, full power after the baseline, heater mark gaps no greater than 1 s, the timeout callback; with a boiler of 9 s dead time, 4.6 s lag and 1.48 C/s, the step response the result callback reports (13.0 s, 3.5 s, 1.35 C/s: long on the dead time, low on the rate) |
| `test_postmortem_logic` | The record, its checksum, what a stop and a boot do to it, the address checks, the names (the `brew` and `steam` labels among them) and the report lines, `guard=` and a stop with no frame after a stacking error among them |
| `test_fault_traps_logic` | 12 cases: the region encodings checked bit by bit against MPU_RASR, the guard placement for every 8-byte stack alignment, which guard an address hit, the margin scan |
| `test_diag_logic` | The line builder, the main stack scan, the per-second rate |
| `test_thermocouple_cutoff` | Upstream's unchanged `Max31855Thermocouple::loop()` against a scripted chip: the over-temperature and read-error cut-off trips at its limits and holds (L-T83-1) |
| `test_pressure_guard`, `test_i2c_recovery` | The stale-pressure rules and the I2C bus recovery |
| `test_zero_cross` | 20 cases: the rules with a model of PSM's interrupt (debounce, divider, level accumulator). Ten minutes of full power at 50 Hz and every power at 50 and 60 Hz never trip; one missing edge never trips; edges that stop with the gate high are cut at 26 ms; an off command with no edge after it is cut; part power, an idle detector, a boot without mains, a stray edge, mains after boot, edges that resume after a fault, and the clock's wrap |
| `test_latch_hold` | 21 cases: errors 4, 64, 65 and 66 are held and 0 and 5 are not; 4, 64 and 65 latch until a restart; each output alone counts (either boiler's setpoint and autotune, pump power, a pump target at power 0, valve, refill, aux); the decision; the race replayed step by step for each held error; the zero-cross fault and the heater-rise trip replace 0, 5 and 66, never a latched fault, also when another task changes the error between the load and the compare-and-set |
| `test_heater_rise_guard` | 40 cases. Fifteen drive the decision directly (the trip when the window ends, 3 C in time, 2.9 C not, the rise from the lowest reading, a falling reading, each condition that holds it off, a sensor in error and NaN, the counter wrapping, a fresh start after a trip). Six check the window: 45 s without a step response or with a broken one, 20.9 s for this machine's, the rise term for a slow boiler, the clamp to 10 and 45 s, a set window, a valve open without the pump. Fifteen run it against the two boiler models with the owner's PID gains, the 0.25 C steps and the controller's filter, each with the window its own autotune gives and the slow one also with the measured one's: the first heat-up from 20 C and from 5 C, a 60 s flush, a 2-minute shot, shots back to back, hot water, three minutes of steaming, steam from cold, an autotune from cold and from hot, setpoint steps up and down, Standby and back; none trips, and no window runs past 16 s (measured model) or 21 s (slow model). A sensor stuck at 30 C trips one window after the start, one that comes off at brew temperature trips with the boiler below 140 C (20.9 s) or 167 C (45 s), and Brew without mains trips after 45 s. Four cover an autotune: it runs under the 45 s window whatever is stored, the stored window is back after it, one under a stored 10 s window does not trip, and a sensor stuck during one trips after 45 s |
| `test_autotune_rest` | 14 cases: the module's wait before an autotune (`fork/display/AutotuneRest.h`). Nine drive the rule: nothing starts without a request, a machine long in Standby starts at once, the rest counts from the last heat, a running pump is no rest, heat during the wait starts it again, it gives up after 2 minutes, a dropped autotune does not start, a lost link starts the rest again, the counter may wrap. Five run the boiler model: an autotune right after heating or a flush measures a short dead time and a window that trips, and after the rest it measures as from rest |
| `test_profile_boiler_step` | 3 cases: the step response that three machine profiles bring before an autotune ([ADR 44](../adr/0044-machine-profiles-bring-a-heater-rise-window.md)) gives a 35 s window, longer than the 20.9 s this machine measured, and every other profile keeps 45 s |

### 9.2 The BlackPill sim

`bash fork/scripts/sim.sh stm32 test` runs the real bootloader and slot A image in Renode against the Robot tests in
`fork/sim-stm32/tests/` ([testing.md](../development/testing.md)). For the fault tests it also builds the test-fault image of
slot A, `env:controller-stm32-blackpill-faulttest-a`, into `.pio/build-faulttest` (`-DGM_STM32_TEST_FAULT_KIND=3
-DGM_STM32_TEST_FAULT_DELAY_MS=10000`), and each test writes the kind it wants into `gm_test_fault_kind` before the fault
time, so that one image covers every kind.

| File | What it shows |
|---|---|
| `no_trap.robot` | A normal image boots for a minute of virtual time with no trap handler hit |
| `fault_traps.robot` | Test faults 3 to 8 each stop through their own vector and leave the expected record. Renode answers a read of unmapped memory with 0, so fault 1 is left to the bench; it does not model `HFNMIENA`, which makes no difference since the stop turns the MPU off first |
| `safety.robot` | A fault turns every output off at once, and so do a failed `configASSERT` in the kernel (fault 12) and `abort()` (fault 13); a stalled loop task (fault 2) trips the task watchdog and the next boot reports it, to the module too; a stalled brew switch task (fault 9) trips it as well, and so do a stalled heater task with the heater on (fault 10) and a stalled pump task with the pump running (fault 11), each within its timeout plus one check of the stall |
| `failsafe_entries.robot` | The fail-safe's other entries turn every output off at once and leave their record: the malloc-failed hook (fault 14), an unused interrupt vector (15), the core's `Error_Handler()` (16), NMI (17) and the stack-overflow hook (18); stalled thermocouple (19) and ADC (20) tasks trip the task watchdog |
| `runaway.robot` | A thermocouple reading open circuit and a boiler past 170 C each trip the runaway stop, and the stop holds |
| `boot.robot`, `plant.robot` | The link-loss stop, with no module at all, and with the outputs on when the pings stop |
| `reset_flags.robot` | Reset flags through the bootloader; a watchdog reset counts as a failed trial |
| `zero_cross.robot` | 5 tests on the plant's zero-cross and the module stand-in: full and half power for 10 s each with no trip; mains turned off with the pump at full power, PA1 low 26 ms later, the fault logged and error 64 at the stand-in, and the gate staying low when mains and pump commands come back; an off command and the link-loss stop each calling `gm_pump_gate_off()` with the gate still high and leaving it low; no mains at boot with the pump asked for, no fault, then the pump running once mains comes |
| `heater_rise.robot` | The plant without mains, a 93 C setpoint, the heater at 100 % with no rise: with no step response the check stops it 45 s later, the stand-in hears error 65 and the heater stays off; with the machine's step response sent first the window is 20.9 s and the trip comes that long after the heater goes to full |
| `pressure.robot` | A pressure target stops when the ADC stops answering, and resumes when it answers; a stale reading without a pressure target raises no error |

### 9.3 Faults on purpose

A test-fault build faults on purpose, so that the stop, the record and the reset can be watched. The trigger is
`fork/stm32/test_fault/gm_test_fault.cpp`, which only `env:controller-stm32-blackpill-faulttest` and its slot A variant
`-faulttest-a` build; they also set `GM_STM32_TEST_FAULT`, which compiles its call into the loop. No daily image has either:
CI's `stm32` job builds every STM32 env and fails if `gm_test_fault_poll` is in a daily image or missing from a faulttest one
(`fork/scripts/ci/build_report.sh`), and a daily env given `-DGM_STM32_TEST_FAULT` does not link. `fork/scripts/build/build_controller_images.sh` and
`fork/scripts/release/release_fork.sh` refuse to run while `PLATFORMIO_BUILD_FLAGS` is set, so a test-fault build never
rides into the module or a release. Flashing over the ST-Link happens only when the owner asks, with the machine unplugged
at the wall (AGENTS.md hard rule 5). Build and flash a test build of slot A, then the normal one again:

```powershell
$env:PYTHONUTF8 = "1"
$env:PLATFORMIO_BUILD_FLAGS = "-DGM_STM32_TEST_FAULT_KIND=1"   # the kind, 1 to 20, below; 3 without it
python -m platformio run -e controller-stm32-blackpill-faulttest-a -t upload
Remove-Item Env:PLATFORMIO_BUILD_FLAGS                         # afterwards: flash the normal firmware
python -m platformio run -e controller-stm32-blackpill-a -t upload
```

The ST-Link upload of slot A also erases slot B, so it drops the fallback; `-e controller-stm32-blackpill` would overwrite
the bootloader ([troubleshooting.md](../development/troubleshooting.md)). With J1 connected, the module's start-up check
sends its own build when the running slot holds a different one, so a test build lasts until the module next starts
(DERIVED from [firmware-update.md](firmware-update.md)).

The test build logs `[W][test] test-fault build: fault <kind> in <ms> ms unless this boot found a record` at the loop's first
pass. 20 s after boot (`GM_STM32_TEST_FAULT_DELAY_MS`), in a boot that found no record, the loop task faults. The boot after
the fault reports it and does not fault again; once a reader has shown the report, press NRST to run the test again (that
boot clears the record). So a slot build on trial crashes once and then confirms itself. Add
`-DGM_STM32_TEST_FAULT_EVERY_BOOT` (test builds only, `gm_test_fault.h`) to fault at every boot, record or not, so that a
slot on trial fails three times and is rejected ([firmware-update.md](firmware-update.md) section 5.3). If a fault does not
happen, the code after it runs an undefined instruction: `stop=usagefault cfsr=0x00010000` (UNDEFINSTR) with `pc` in
`gm_test_fault_poll()`.

Kinds 9 to 11, 19 and 20 need the handle of a task other than the loop. The mark says nothing of who made it, so the test-fault code
asks the kernel for the task by the name its creator gave it, `DigitalInput::loop`, `Heater::loop`, `DimmedPump::loop`, `Max31855Thermocouple::monitor` or `ADSAdc::loop`
(`xTaskGetHandle()`, which only the faulttest envs build). The brew and the steam switch share their name, so it suspends
the first one found and, if the brew switch's slot still moves after twice its longest normal pass (200 ms), keeps that one
suspended while it tries the next, then resumes the wrong one. The supervisor then sees the slot's mark go stale; the
record holds the task's number (`task_watchdog::Task`: 5 for the brew switch, 1 the heater, 4 the pump, 2 the thermocouple, 3 the ADC), which the next
boot reports by its label (`task=brew`, `heater`, `pump`, `tc`, `adc`). `uxTaskGetSystemState()`, which would list every task, cannot
be used: it measures every stack, the running task's too, and reading that one's guard faults.

A task is suspended only while it waits between passes (`eTaskGetState()` gives `eBlocked`), not part-way through a pass
that time slicing interrupted, where it could hold a lock the loop task needs next. Kinds 10 and 11 keep their task
suspended only if its output is on, or comes on within 250 ms, read from the pin's output data register after the
suspension; otherwise the task is resumed and tried again at the next loop pass. The heater's task alone switches the
heater, so the heater stays on until the stop. The pump's task only sets the power, and the zero-cross interrupt keeps
firing the gate at it, so the pump runs on. The gate is on only in the half-cycles the interrupt fires it, which is why it
is watched rather than read once: a read once per loop pass can keep landing in the same phase of that pattern, and with
one the sim's pump test saw no suspension in 4 s. Each suspension logs
`[W][test] suspended task <name> at <uptime> ms to stall slot <label>`; the sim's tests compare that uptime with the
record's.

| Kind | What it does | Expected record |
|---|---|---|
| 1 | Reads from 0x60000000, where the F411 has no memory (no FMC): a precise bus error | `stop=busfault ipsr=5`, `pc` = the `ldr` in `gm_test_fault_poll()`, `cfsr=0x00008200`, `hfsr=0x00000000`, `bfar=0x60000000`, `exc=0xffffffed` (or `0xfffffffd`) |
| 2 | The loop task blocks for good and stops marking itself alive | About 2 s later `stop=task-stall task=loop ipsr=0`, `at` in the supervisor task, then `reset=iwdg,pin` 1.4 to 3.8 s after the stop |
| 3 | Reads through a null pointer | `stop=memmanage ipsr=4`, `cfsr` with `0x00000082` (DACCVIOL, MMARVALID), `mmfar=0x00000000`, `pc` in `gm_test_fault_poll()` |
| 4 | Divides a 32-bit integer by zero | `stop=usagefault ipsr=6`, `cfsr=0x02000000` (DIVBYZERO), `pc` = the `sdiv` in `gm_test_fault_poll()` |
| 5 | Recurses in the loop task until its stack reaches the guard | `stop=memmanage ipsr=4 guard=loop`, `cfsr` with `0x00000082`, `mmfar` in the guard, `pc` in `gm_test_fault_descend()`; with MSTKERR (`0x10`, the exception's own frame landed in the guard) `pc=0` |
| 6 | Calls into RAM | `stop=memmanage ipsr=4`, `cfsr=0x00000001` (IACCVIOL), `pc` = the RAM address (`ramCode`), `lr` in `gm_test_fault_poll()` |
| 7 | Moves the loop task onto the main stack and recurses there, with the kernel's interrupts masked | `stop=memmanage ipsr=4 guard=msp`, `cfsr` with `0x00000082`, `mmfar` in 0x2001FC00 to 0x2001FC1F, `exc=0xffffffe9` or `0xfffffff9`; `pc` as for 5 |
| 8 | Divides a 64-bit integer by zero | `stop=usagefault ipsr=6`, `cfsr=0x02000000`, `pc` in `__aeabi_ldiv0`, `lr` in `gm_test_fault_poll()` |
| 9 | Suspends the brew switch's task, which stops marking itself alive while every other task runs on (T-83's bench stall test uses it) | About 2 s later `stop=task-stall task=brew ipsr=0`, then the reset as for 2. If no task of that name stops the slot's mark, the undefined instruction above |
| 10 | Suspends the heater's task at a moment the heater is on, which stays on while every other task runs on | Within 2.1 s of the suspension (its 2 s timeout and one 100 ms check) `stop=task-stall task=heater ipsr=0`, the heater off at the stop, then the reset as for 2. If no task of that name stops the slot's mark, the undefined instruction above |
| 11 | Suspends the pump's task at a moment the pump's gate is on; the zero-cross interrupt keeps running the pump at its last power | Within 1.1 s of the suspension `stop=task-stall task=pump ipsr=0`, then the reset as for 2; otherwise as for 10 |
| 12 | Calls `uxQueueMessagesWaiting()` with a null queue handle, which fails the kernel's own `configASSERT` | `stop=assert code=1 ipsr=0`, `pc` in `uxQueueMessagesWaiting()`: the kernel is built with the fork's `configASSERT` |
| 13 | Calls `abort()`, which newlib ends in `_exit()` | `stop=exit code=10 ipsr=0`, `pc` just after the call in `_exit()` |
| 14 | `malloc()` of 192 KB, more than the whole RAM, so newlib's `_sbrk_r` calls the malloc-failed hook | `stop=malloc code=2 ipsr=0` |
| 15 | Enables the FPU's interrupt, which nothing handles, and makes it pending through the NVIC | `stop=unused-vector code=12 ipsr=97` (16 + `FPU_IRQn`) |
| 16 | Calls the core's `Error_Handler()`, which `hal_conf_extra.h` sends to the stop | `stop=error-handler code=9 ipsr=0`, `pc` in `gm_test_fault_error_handler()` |
| 17 | Sets `SCB->ICSR.NMIPENDSET` | `stop=nmi code=8 ipsr=2` |
| 18 | Overwrites the first 16 bytes of the heater task's stack while that task waits | At its next switch away `stop=stack-overflow code=3 ipsr=14` (PendSV) naming `Heater::loop`. A real overflow of the running task cannot reach this hook: its 32 B MPU guard covers those bytes and faults first (kinds 5 and 7), so only a stray write from another task does. If no task of that name exists, the undefined instruction above |
| 19 | Suspends the thermocouple's task; the heater's task heats on with the last reading | Within 1.1 s of the suspension `stop=task-stall task=tc ipsr=0`, then the reset as for 2; otherwise as for 10 |
| 20 | Suspends the ADC's task, so the pressure samples stop. In POWER mode, as in the sim's test, the pump runs on; with a pressure target the stale guard holds it off after 100 ms and raises the pressure-sensor error after 1 s | Within 2.1 s of the suspension `stop=task-stall task=adc ipsr=0`, then the reset as for 2; otherwise as for 10 |

In every kind the outputs must go off at the moment of the stop. The sim checks that (`safety.robot`, `failsafe_entries.robot`); on the board it was
seen for kinds 9 and 10, the heater output driven low at the stop (section 9.4).

### 9.4 Not yet verified on the machine

- **Seen on the owner's board** (BENCH, mains unplugged, 2026-12-06, T-12, L-155): the diagnostics at idle, and the
  post-mortem with test faults 1 and 2, in a build from before the fault traps. Outputs going off at the stop could not be
  seen then: with no module the controller already held them off.
- **On the machine** (BENCH, 2026-12-07): an autotune with heater mark gaps of 999 and 1000 ms and no reset (T-27, L-167).
- **On the machine** (BENCH, mains unplugged, 2026-12-11,
  [#219](https://github.com/pvyleta/gaggimate/issues/219)): test faults 1, 3 to 8, 12 and 13 each left the stop of
  section 9.3 and the watchdog's reset; 9 and 10 stopped a stalled brew-switch and heater task as `task-stall`, with the
  heater output on and then low while still driven.
- **Built, host-tested and sim-tested only**: the zero-cross watchdog's trip (T-71,
  [#163](https://github.com/pvyleta/gaggimate/issues/163)), the heater-rise check (T-77,
  [#169](https://github.com/pvyleta/gaggimate/issues/169)), the pressure sensor error (T-72,
  [#164](https://github.com/pvyleta/gaggimate/issues/164)), and the stop of a stalled pump task with its gate on (test
  fault 11, [#175](https://github.com/pvyleta/gaggimate/issues/175)), which needs zero-crosses.
  Of these, the owner accepted the heater-rise check and the stalled pump task without a run on the machine on 2026-12-24
  ([#431](https://github.com/pvyleta/gaggimate/issues/431), [lab notebook](../lab-notebook/2026-12-24.md)).
  Safety paths are tested on the machine only with the set-up of
  [mains-test-rules.md](../safety/mains-test-rules.md).
- **Built and host-tested only**: the latch hold ([#312](https://github.com/pvyleta/gaggimate/issues/312),
  `test_latch_hold`). No sim test reaches the race it closes (`fork/sim-stm32/README.md`, "Not reached in the sim").
