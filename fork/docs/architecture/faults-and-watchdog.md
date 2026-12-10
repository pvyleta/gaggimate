# Faults, watchdogs and protective stops on the BlackPill

## 10. Bring-up diagnostics (T-06)

Built only with `-DGM_STM32_DIAG`, which `env:controller-stm32-blackpill` sets for now (the stock `controller` and the display
envs never see it); delete the flag from the env to build without. One task, `diag`, writes a record to USB CDC every 10 s
(`GM_DIAG_PERIOD_MS`) while a terminal has the port open, and nothing while none does. Not run on hardware: every number below
is what the code is built to log, and every threshold is DERIVED from the source or UNVERIFIED until T-12 reads a real log.
Capture the log with a reader that never stops draining the port, so that no line is lost to a full queue (L-149; since T-17 a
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
  `exc=0xffffffed` (or `0xfffffffd`). Before T-61 it was `stop=hardfault ipsr=3 hfsr=0x40000000`, as T-12 saw (L-155). If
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
check (L-152) when adding a library that uses interrupts.

**Exception entry.** The fault vectors now switch to a 512-byte stack of their own (`gm_fault_stack`) before they call the stop,
instead of restarting the main stack at its top as T-04 did, so a frame that a fault inside an interrupt stacked near the top of
the main stack is still intact when the stop reads its PC and LR. No memory is read before the outputs are off.

**Limits.** Not run. If writing the record faulted (it should not), the outputs would already be off and the chip would lock up
until the watchdog reset it, with no record. A stop before `setup()` has started the watchdog (a fault in a static constructor, a
clock that does not start) is recorded, but nothing resets the chip, so it is reported only after a manual reset. A power-off
may lose the record. The report goes only to a terminal that opens the port; a host that has the port open but does not read gets
nothing new, and the record is marked seen once its line is queued, not once it is read.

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
  432 of 512 B (`idle`, L-155). The main stack gives 32 B (992 B usable; T-12 read 672 to 800 B free).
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
each of which stops through its own vector and leaves the expected record (L-186). Faults on purpose: test faults 3 to 8
(section 11). Not yet on the machine: the bench steps are in T-61 (#153).

## 15. Heater runaway check (T-77, 2026-12-09)

**Why.** The controller stops the heater when the filtered boiler reading goes above 170 C (`MAX_SAFE_TEMP`), when a read
gives 0 C or below, and when half of the last 20 reads fail (`Max31855Thermocouple.cpp`). The code calls that "thermal
runaway", but nothing checked that the boiler warms while the heater runs. A thermocouple that has come off the boiler, or
whose wires have shorted together away from the tip, reads a valid room temperature: the PID holds 100 %, and nothing stops
the heater before the boiler's thermal fuse (if it is still in the circuit, Q-16) or the module's standby timeout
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

**Why these numbers.** From the boiler's response on this machine (L-167) and a model of it in the host test.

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

**What it cannot see** (R-26). A reading that rises with the heater, only too little or offset: a thermocouple resting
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
  the swap to GaggiMate lost that (L-196).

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
