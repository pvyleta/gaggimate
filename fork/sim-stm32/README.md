# BlackPill sim (SQ-07)

The fork's STM32 controller on the PC: the real bootloader (`env:stm32-bootloader`) and the real slot A image
(`env:controller-stm32-blackpill-a`, the `slot.bin` the module carries) boot on a simulated STM32F411 in
[Renode](https://renode.io) 1.17.1, with models of the two sensors the boot check looks for. The image is unchanged but for
two waits in which the simulated CPU sleeps (`sleep_when_idle.py`, "What makes the sim slow" below). The
controller log comes from a CPU hook on `gm_remote_log_append()`, which every `gm_log` line passes through.

Since stage 4b the flash interface, the reset flags, the watchdog, the DMA and the clocks behave like the chip's where a
controller update depends on them (four C# models in `models/`, below), so the bootloader's update mode can be tested
here: the tests send it a whole image over J1 and it installs it.

Since stage 4c the machine is around the board: a plant model (`models/GaggiPlant.cs`) pulses the mains zero-cross into
PA0, watches the heater, pump, valve and alt outputs, and runs a boiler and a pump circuit that feed the two sensor models.
A stand-in for the module (`tests/module.py`) keeps J1 up, pings and sends the commands, so the real controller heats the
simulated boiler to its setpoint and holds it. The plant's numbers are plausible, not calibrated (below).

Since stage 4d the tests break the machine on purpose and watch the controller's safety paths: a thermocouple that reads
open circuit, a heater relay welded shut, a fault and a stalled task, each with the outputs on (`tests/runaway.robot`, `tests/safety.robot`, `tests/task_stalls.robot`).
Which suite covers which safety path, and what stays with the machine: [Safety paths](#safety-paths).

Background and limits: [SQ-07](https://github.com/pvyleta/gaggimate/issues/92) (stage
4) and the stage 3 report, [stage-3-feasibility.md](https://github.com/pvyleta/gaggimate/blob/40fc377f7213b1092cad35db7244a0f84b726ee1/docs/fork/side-quests/SQ-07/stage-3-feasibility.md).
"Sim-tested" is never "verified on the machine" (AGENTS.md, hard rule 7).

## Run it

From Git Bash in any checkout under `C:\` (WSL2 with Ubuntu, set up once with `bash fork/scripts/sim.sh setup`):

```bash
bash fork/scripts/sim.sh stm32 run --for 30   # build both images on Windows, boot them in Renode in WSL2 for 30 s virtual time
bash fork/scripts/sim.sh stm32 run            # the same, until Ctrl+C or: bash fork/scripts/sim.sh stm32 stop
bash fork/scripts/sim.sh stm32 run --for 180 --heat 93   # with the module stand-in on J1: the boiler heats to 93 C and holds
bash fork/scripts/sim.sh stm32 test --jobs 8  # every Robot suite in tests/ (renode-test), 8 at once; non-zero exit if one fails
bash fork/scripts/sim.sh stm32 test --slow --jobs 8   # the same with the slow tests (below), as the nightly CI run does
bash fork/scripts/sim.sh stm32 test fork/sim-stm32/tests/flash.robot   # one suite, whole (slow tests too)
```

- The first `run` or `test` installs Renode 1.17.1 (the Linux portable build, checksum-pinned, in `~/.local/opt` inside
  WSL) and a Python venv for `renode-test` (`~/.venvs/renode`). `bash fork/scripts/sim.sh stm32 setup` does only that.
- The images are built by Windows PlatformIO through WSL interop, as the web UI is, so they carry the checkout's real
  version. `--no-build` skips the build.
- Each run writes a folder under `~/.cache/gm-sim/<checkout>/stm32-runs/` (`latest` links to the newest one; the script
  prints the path as Windows sees it): `controller-log.txt` (every `gm_log` line and the hook marks, stamped with virtual
  time), `renode.log`, `renode-console.txt`, and the generated `setup.resc` and `run.resc`.
- Before Renode starts the machine, `run.sh` loads `setup.resc` once in a Renode of its own (`check.resc`, output in
  `check.txt`) and stops with Renode's message if it does not load, such as a C# model that does not compile. Without
  that check such an error left Renode waiting, without a word, until the time limit (T-64).
- The controller log also gets the plant's lines (each output change, and every 5 s the boiler, the heater's share, the
  pressure, the pump's duty, the valve and the zero-cross rate) and, with `--heat`, the stand-in's (link up and down, what
  it sent, the controller's errors, and every 5 s what the controller reports over J1).
- `--heat SETPOINT` (whole degrees C) starts the module stand-in on J1 with that boiler setpoint. Without it nothing pings
  the controller, which stops its outputs after 20 s (the link-loss stop).
- `--monitor PORT` opens Renode's monitor on a telnet port (prompt `(blackpill)`). The models' names there:
  `gpioPortA.plant`, `gpioPortA.max31855` and `i2c1.ads1015` (below).
- `run.sh` downloads Renode's STM32F40x register descriptions (SVD) once, checks them against a pinned SHA-256 and keeps
  them in `~/.cache/gm-sim/`; the stock platform file fetched them at every load, with no time limit.
- One `stm32 run` runs at a time; it does not conflict with `display-sim`. `stm32 status` lists every Renode, a run's
  or a test run's, with its folder; `stm32 run` and `stm32 test` name the others they find, which slow them down but do
  not change their results. `stm32 stop` stops only the run.

## The tests

`tests/*.robot`, run by `stm32 test`; the table below says what each suite checks. The fault tests boot the test-fault
slot A image (`env:controller-stm32-blackpill-faulttest-a`), which `stm32 test` builds into `.pio/build-faulttest`, and
read the post-mortem record from the hook at `gm_postmortem_boot`. Timeouts are virtual time, so the results do not
depend on the PC's load. The tests take values and times from the lines the hooks, the plant and the stand-in
log: `RCC_CSR` at the bootloader's first instruction, BKP18R and BKP19R at the application's, and the virtual time at the
end of every line (` t=<seconds>`, read with `Time Of`). They never read firmware state after a log tester pause, which
lands at the end of a quantum, or not at all when the line was already logged. The tests that drive the bootloader over
J1 use `tests/j1.py`, a small stand-in for the module's update sender (BEGIN, DATA, END, INFO and ACTIVATE framed as
`UartFraming.h` frames them), checked against the bytes `test/fork/test_frozen_link` records; the plant tests use
`tests/module.py`, the stand-in for the module's protocol side (below).

### Slow tests, and what makes the sim slow

A test that needs minutes of virtual time and guards something no other test covers is tagged `slow` (`Test Tags    slow`
in its file). `stm32 test` and pull-request CI leave those out; `stm32 test --slow`, the nightly workflow
`fork-sim-nightly.yml` (only when master changed something the sim is made from since the last full run that passed) and
the checks before a release (fork/docs/runbooks/releasing.md section 6) run them, and so does naming the file. On 2026-12-10
the only one is `boiler_hold.robot`.

Renode runs the controller's instructions at 90 to 100 million a second on the owner's PC (2026-12-09, #223), but every
access to a modelled peripheral register leaves the translated code for the C# models and costs microseconds. The
application in normal running makes about 276,000 of them per virtual second (the pressure ADC's timer re-arms, its I2C
transfers, task switches); the bootloader's update mode polls SysTick, the DMA counter and the watchdog about 1.1 million
times per virtual second, so it runs slower than real time even at 25 MHz. 94 % of the application's instructions only
wait (2026-12-30, #657). So the tests

- run an image that sleeps while it waits: `sleep_when_idle.py` puts a WFI into the empty `loop()`, which FreeRTOS's idle
  task calls, and into the second that `PSM::cps()` waits at start. Nothing else in the image differs from the one the
  board gets but the slot header's checksums. `stm32 run` uses it too;
- skip the timer writes that change nothing (`models/GaggiF411Timer.cs`), two thirds of all timer writes. With both, a
  virtual second of normal running takes 1.0 s in place of 2.0 s, and that second at start 0.5 to 2 s in place of
  4.4 s (a cloud machine with 4 CPUs);
- run the wait after a stop at 1 MIPS: `recordAndSpin()` drives the outputs off again and again until the watchdog's
  reset 2 s later, and at 96 MIPS those register writes took 25 s of a 30 s test. A hook in `run.sh` lowers the CPU's
  rate once the outputs are off; the reset sets it back (`models/GaggiF411Rcc.cs`);
- let the emulation run ahead of real time (`Load The Machine` in `common.resource`): by default Renode holds virtual
  time back to real time whenever the PC could go faster, as in the bootloader and the controller's first seconds;
- keep each file to a few minutes, so that `--jobs` and CI's shards balance; a test that needs a long watch gets a file
  of its own (`no_trap.robot`, `followup_info.robot`, `runaway.robot`, `task_stalls.robot`), and `stm32 test` starts the longest files first
  (`tests/weights.txt`, which CI's shards also use);
- boot from reset in every test. Renode's saved states (`Provides` and `Requires`) could skip the boot, but not cheaply
  here (tried on 2026-12-09, #223): the Python hooks that write the controller log cannot be saved, so they come off
  before a save and go back after a load, and a load also loses the monitor's `reset` macro, so the first reset after
  it never reaches the bootloader. Only tests that need nothing before the boot but the image could share a state (the
  five deliberate faults of `fault_traps.robot`), about a minute of the suite's summed time, so the tests do not use it.

| Suite | What it checks, on the real images |
|---|---|
| `boot.robot` | Boot to "Initialization done", then the 20 s link-loss stop. |
| `flash.robot` (G1) | The bootloader installs the real image sent over J1 into a slot full of junk: every sector of slot A erased once, nothing left past the image, the new image boots on trial; the first erase holds BSY for 250 ms. A write over unerased flash reads back wrong and the bootloader refuses the chunk. Injected erase and program faults each reach the bootloader as the matching refusal. A reset halfway through an erase leaves the sector half erased. |
| `reset_flags.robot` (G2) | Power-on flags reach BKP18R and RMVF clears them. A hung application is reset by the watchdog with IWDGRSTF, and the bootloader counts the failed trial in the slot header. |
| `dma.robot` (G3) | The J1 helper against the frozen bytes. The update mode receives 12,285 bytes and then a frame across the end of its 4 KB DMA ring, and answers it. |
| `models.robot` | The models' edge cases through register accesses from the monitor, not through the firmware: the keys unlock the flash and writing LOCK relocks it, a reset mid-program leaves the word as it was, a store during BSY keeps the first store's error, an erase set to fail erases nothing when a reset cuts it short, the monitor helpers refuse ranges outside flash, a locked watchdog write changes nothing, the PLL locks only with its input oscillator on. |
| `clocks.robot` (G4) | 16 MHz out of reset, 96 MHz in the application, 25 MHz in the update mode, which gives up after 30.0 s of virtual time and resets with SFTRSTF. |
| `plant.robot` (4c) | The controller counts 100 zero-crosses a second on PA0 and divides down to 50 Hz. With the stand-in sending the display's default gains and a 93 C setpoint, the heater runs at full power far below the setpoint, the boiler rises 1.0 to 2.0 C/s, and the controller's own reports over J1 follow the plant 0.75 to 1.75 s behind (its filter's lag). With the heater on, the valve open, the pump at full power and the alt relay (SSR2) on, the stand-in stops pinging right after a ping: the outputs stay on, then go off together with the link-loss stop 21.0 to 21.4 s after that ping (the alt relay too, and the pump's gate with no pulse after the stop) and stay off, and the controller reports error 5 once the link is back. |
| `boiler_hold.robot` (4c, slow) | With the same stand-in, a cold boiler heats at full power, reaches the setpoint in about a minute, overshoots by under 3 C and stays within 1 C under and 3 C over for the next minute, the heater cycling at part power; the controller's reports follow the plant. About 140 s of virtual time. |
| `refusals.robot` (T-76) | What the module's answers to a refused update rest on, with `j1.py` in the module's place and `module.py` heating: a controller that heats with no pings refuses `BEGIN` as busy at the module's first three tries and takes the fourth, 35 s after the first refusal, once its link-loss stop has turned everything off; after an `ActivateReason::NoActivationLeft` refusal (slot A's 8 activation pairs filled) the bootloader still waits and takes a `BEGIN` at once. The update gate (`GmControllerHooks::enterUpdate()`) with the heater's setpoint at 0: with only the pump on, and with only the valve open, `BEGIN` is refused as busy, the output stays on and no reset follows for 4 s. |
| `followup.robot` (T-37) | The module's follow-up after a refused ACTIVATE, with `j1.py` in the module's place: INFO every second keeps the update mode past 30 s, and the ABORT the follow-up now sends ends it at once and slot A starts (`followup_info.robot`); one INFO and then silence ends it 30 s after that INFO; with no valid slot an ABORT only resets into the same wait. |
| `safety.robot`, `task_stalls.robot`, `runaway.robot` (4d) | Each test switches the heater, the valve, the pump (at full power, where PSM never holds its gate low by itself) and the alt relay (SSR2, PA8) on through the stand-in, breaks something and checks from the plant's lines when the outputs go off; the pump's gate falls with the stop, the plant logging the pump off 2.5 to 2.52 s after it. In `runaway.robot`: the thermocouple reads open circuit from power-on: the heater never comes on, though the module asks for 93 C, and the 10th failed read trips the thermal-runaway stop (error 4). The thermocouple reads open circuit with the heater on: the heater goes off 2.25 s after the first failed read (the 10th failure in a row), the thermal-runaway stop 0.25 s later turns off the valve, the alt relay and the pump, and the module hears error 4. The heater relay welds shut with the boiler at 160 C: the runaway stop comes at the first reading over 170 C (170.02 C) and turns off the alt relay and the pump, and the boiler goes on heating. Both stops hold with the cause gone and the module sending its whole state again. In `safety.robot`: a null-pointer read in the test-fault image: every output off at the same instant in the log as the MemManage handler, the watchdog's reset 2.0 s later, nothing on through the next boot. The loop task stalls: the outputs stay on until the task watchdog stops the controller at 12.2 s of uptime, the watchdog resets the chip 1.9 s later, and the next boot sends the module `reset=iwdg,pin` and `stop=task-stall ... task=loop` over J1. The heater's task is suspended with the heater on (#175): the heater stays on until the stop 2.1 s later, which names the heater task; the pump's task is suspended with the pump at full power: the pump runs on until the stop 1.1 s later, which names the pump task. A failed `configASSERT` in the kernel and `abort()` each turn every output off at the same instant as the stop, whose record names `uxQueueMessagesWaiting()` or `_exit()`. |
| `pressure.robot` (T-72) | With the valve open and a 9 bar pressure target (`module_pressure 9`), the ADS1015 model hangs (`Answering false`): the controller recovers the bus within 0.5 s (here 29 ms: three 10 ms conversion timeouts), its pump's last pulse comes under 0.2 s after the hang, and 1.0 to 1.4 s after it the controller closes the valve, with its error line, and the stand-in receives error 66. When the chip answers again the samples come back at once and error 0 follows 1.0 to 1.3 s later. In Standby the same hang is recovered and the controller reports 0.00 bar, with no error. |
| `fault_traps.robot` (T-61), `no_trap.robot` | Each trap of the test-fault image (a null-pointer read, a 32-bit and a 64-bit division by zero, a task's and the main stack's overflow into its guard, a call into RAM) faults through its own vector and ends in the fail-safe stop, and the next boot finds a record that names it. `no_trap.robot`: the normal image runs a minute without a trap. |
| `failsafe_entries.robot` (#280) | The fail-safe's other entries (the malloc-failed hook, an unused interrupt vector, the core's `Error_Handler()`, NMI, the stack-overflow hook) and a stall of the thermocouple's and of the ADC's task, each with the outputs on: every output off at the stop, nothing on through the watchdog's reset, and the record. |
| `heater_rise.robot` (T-77, #352) | The heater-rise check ([ADR 43](../docs/adr/0043-the-heater-rise-check-is-on.md)): with no mains the heater runs at 100 % and nothing warms; 45 s later the check stops it, the stand-in hears error 65, and the heater stays off. With the machine's step response sent first (`module_step 9 4.6 1.48`) the window is 20.9 s. |
| `zero_cross.robot` (T-71) | The pump's zero-cross watchdog, with the plant's zero-cross and the module stand-in asking for the pump. At full and at half power on 50 Hz mains it never trips. When the plant's mains goes off with the pump at full power, PA1 goes low 16 to 27 ms later (26 or 27 ms after the last edge), the controller logs the fault, turns the heater and the valve off with it and reports error 64, and mains and pump commands that come back do not raise the gate again. An off command and the link-loss stop each drive the gate low through `gm_pump_gate_off()` while it is still high. With no mains at boot, asking for the pump does nothing and raises no fault, and mains that comes later runs the pump. |

## Safety paths

The safety paths of AGENTS.md hard rule 1 and the fork's other stops, where the sim tests them, and the gaps
(2026-12-12). "Not reached in the sim" lists paths that no sim test would catch if they broke.

| Safety path | Tested in the sim | Not reached in the sim |
|---|---|---|
| Thermal-runaway stop (`Max31855Thermocouple`, `GaggiMateController::thermalRunawayShutdown`) | `runaway.robot`: 10 of 20 failed reads (open circuit), a reading over 170 C (welded relay), each turning the pump, the valve and the alt relay off; the stop holds | Shorts to GND or VCC (the same branch as open circuit); a reading of 0 C or below counting as a failed read (host tests only, `test_thermocouple_cutoff`); real sensor noise |
| Heater held off until the thermocouple's first valid read | `runaway.robot`: the thermocouple reads open circuit from power-on, the module asks for 93 C, and the heater never comes on | |
| Autotune's aborts (sensor error, over 125 C, `Heater::loopAutotune`) | | Not tested: `module.py` has no autotune command, and no host test drives the abort either |
| 20 s link-loss stop | `boot.robot` (no module): the stop 20.9 to 21.4 s after "Initialization done"; `plant.robot` (outputs on, the alt relay included, pings stop): 21.0 to 21.4 s after the last ping, every output off with it | The module's side of a link drop (T-75, shelved) |
| Fail-safe stop (`gm_failsafe_stop` and the fault vectors) | `safety.robot`: outputs off at once at a fault, a failed `configASSERT` in the kernel and `abort()` (through `_exit`), nothing on through the reset, the alt relay (SSR2, PA8) included and the pump's gate at full power, so that PSM cannot hold it low for a stop that missed it; `failsafe_entries.robot` (#280): the malloc-failed hook, an unused interrupt vector, the core's `Error_Handler()`, NMI and the stack-overflow hook (a task's checked stack bytes overwritten by another task); `fault_traps.robot`: each trap (null pointer, division by zero, stack overflows, code in RAM) and its record | The bus-error fault (Renode reads 0 from unmapped memory), so the `BusFault_Handler` entry; the `HardFault_Handler` entry (no test fault escalates to HardFault); the stack-overflow hook through a real overflow, which the running task's MPU guard turns into a MemManage fault first; outputs off at power-on: Renode starts the pins low and the plant counts a reset as every output off |
| Zero-cross watchdog of the pump gate (T-71, `gm_zero_cross.h`) | `zero_cross.robot`: mains cut at full power, the gate low 26 ms later, the heater and the valve off at the stop, and error 64; no trip at full and half power; no fault without mains at boot | A failed detector with mains still on (needs a hardware change) |
| Task watchdog | `task_stalls.robot`: the loop task stalls from 10 s of uptime, the stop turns the outputs off at 12.2 s; the brew switch's task is suspended from 10 s (T-83), the same stop names it; the heater's task is suspended with the heater on and the pump's with the pump running (#175), and each stop comes within the task's timeout plus one check, with that output on until then; `failsafe_entries.robot` (#280): the thermocouple's and the ADC's tasks suspended, the same stop names them; `reset_flags.robot`: a hung processor, reset by the hardware watchdog | The LSI's 17 to 47 kHz spread (1.4 to 3.8 s); a stall of the steam switch's task; a task that never starts, which only the 15 s start-up budget catches |
| Pressure-sensor stop (T-72, error 66) | `pressure.robot`: the ADC hangs while the pump regulates on pressure: the pump held off, then error 66 with the valve closed at the stop; the error clears once readings are back | A real I2C failure (Renode's I2C model cannot fail a transfer or hold SDA low) |
| Latch hold (`GmControllerHooks::holdLatch()`, errors 4, 64, 65 and 66) | | Not tested: the race it closes is a command that passed its error check a few instructions before a stop, and nothing in `module.py` or the models reaches that window: it would take a test hook in the firmware or a Renode breakpoint inside the handler, at an address that moves with every build. Host-tested only (`test_latch_hold`) |
| The update gate (an update refused while an output is on) | `refusals.robot`: refused while the heater is on, taken after the link-loss stop; refused with only the pump on and with only the valve open, the heater's setpoint at 0 | |
| Heater-rise check (T-77, #352) | `heater_rise.robot`: the trip without mains, 45 s after the heater goes to full, or 20.9 s with the machine's step response ([ADR 43](../docs/adr/0043-the-heater-rise-check-is-on.md)) | A boiler that heats with the check on: `plant.robot`'s heat-up and `boiler_hold.robot` |
| Post-mortem | `fault_traps.robot`: the record of each trap; `task_stalls.robot`: the report the module gets over J1 after the watchdog's reset | The report over USB (USB is placeholders only) |

## The models

C# files that Renode compiles at load time (`run.sh` includes every `models/*.cs`). The five `GaggiF411*` models start from
Renode's own (MIT licence, `models/LICENSE-renode-MIT.txt`); each file's header says what it changes and what it leaves out.

| Model | Replaces | What it adds |
|---|---|---|
| `GaggiF411Flash.cs` (`flash_controller`) | `STM32F4_FlashController` | The F411's sector table; BSY for the datasheet's typical erase and program times in virtual time; CPU writes checked for PG, PSIZE, row and write protection, and AND-only (a write over unerased flash reads back wrong, no flag); the chip's error flags; fault injection; a reset during an erase leaves the sector torn. |
| `GaggiF411Rcc.cs` (`rcc`) | `STM32F4_RCC` | Reset flags as the chip keeps them (power-on, pin, software, watchdog; RMVF clears them); SYSCLK from CR/PLLCFGR/CFGR, with SysTick, the DWT and the CPU's instruction rate following HCLK. |
| `GaggiF411Iwdg.cs` (`iwdg`) | `STM32_IndependentWatchdog` | Resets through the RCC, which sets IWDGRSTF first. |
| `GaggiF411Timer.cs` (`timer1` to `timer5`, `timer9` to `timer11`) | `STM32_Timer` | A software update event (EGR.UG) loads a preloaded ARR at once, as the chip does, so each esp_timer one-shot on TIM3 runs for its own length, not the previous shot's (#225). |
| `GaggiF411Dma.cs` (`dma1`, `dma2`) | `STM32DMA` | Circular mode; EN cleared at the end of a normal transfer; a stream starts from its programmed addresses. |
| `GaggiMax31855.cs` (`gpioPortA.max31855`), `GaggiAds1015.cs` (`i2c1.ads1015`) | (none) | The boot check's two sensors; temperatures, the thermocouple fault and voltages are properties, settable from the monitor (the plant sets the temperature and AIN0). The ADS1015 can hang (`Answering`, T-72); Renode's I2C controller model cannot fail a transfer or hold SDA low, and taking the device out of its child collection left it answering (2026-12-09). |
| `GaggiPlant.cs` (`gpioPortA.plant`) | (none) | The machine around the board, in virtual time: a 1 ms low pulse on PA0 at each mains zero-cross (100 a second at 50 Hz); the heater (PA15), pump gate (PA1), valve (PC13) and alt relay (PA8) logged as they change, the pump as on and off with its duty; a first-order boiler (1360 W heater, about 920 J/K, 0.8 K/W to the room, cooled by the water drawn through the valve) that sets the MAX31855's temperature; a pump circuit (a vibration pump's flow falling with pressure, a puck, a 12 bar over-pressure valve) that sets the transducer's voltage on AIN0. Constants and their sources are in one block at the top of the file. |

From the monitor (`stm32 run --monitor PORT`, or `Execute Command` in a test):

```
flash_controller FailNextErase            next sector erase leaves one word unerased, no flag
flash_controller FailNextErase 0x10       next sector erase sets WRPERR (any FLASH_SR error bits) and erases nothing
flash_controller FailNextProgram          next word programmed reads back wrong, no flag
flash_controller FailNextProgram 0x80     next word programmed sets PGSERR and is not written
flash_controller ResetDuringNextErase 0.5 the machine resets halfway through the next sector erase
flash_controller Fill 0x4000 0x200 0      write flash directly, as the ST-Link would (offsets from 0x08000000)
flash_controller CountNotErased 0x4000 0x3C000
flash_controller EraseCount 5
rcc HClock                                HCLK in Hz; nvic Frequency, dwt Frequency and cpu PerformanceInMips follow it
cpu IsHalted true                         a hung CPU: the watchdog resets the chip after its timeout
gpioPortA.plant BoilerC 90                the boiler's water temperature now, in C
gpioPortA.plant MainsHz 0                 no mains: no zero-cross, and the heater and pump do nothing (50 by default)
gpioPortA.plant PressureBar 9             the pressure at the transducer now, in bar (i2c1.ads1015 Ain0 is overwritten)
gpioPortA.plant HeaterStuckOn true        the heater's SSR welded shut: full heat to the boiler whatever PA15 says
gpioPortA.max31855 Fault 1                the thermocouple reads open-circuit (2 short to GND, 4 short to VCC, 0 none)
i2c1.ads1015 Answering false              the ADC hangs: writes ignored, reads 0, no conversion finishes (T-72); true brings it back
```

The module stand-in, `tests/module.py` (IronPython, `include @fork/sim-stm32/tests/module.py`; `--heat` loads and starts it), runs
on Renode's clock: the keepalive handshake, frame ids and ACKs with one frame in flight, a ping every 2 s, the gains and
outputs' state at link up and again as the module re-sends them. It is built from `lib/NanoPbComm` (`UartFraming.h`,
`UartTransport.cpp`, `Endpoint.cpp`, `proto/gaggimate.proto`), the display's `Controller.cpp` and, for the controller's
log, `UartLog.h` and the display's `ControllerLog.cpp`. Stage 5, shelved (T-75 (#167)), would put the module's own
code in its place.

```
module_start 93     start it with a 93 C boiler setpoint (0: heater off)
module_setpoint 95  a new setpoint
module_pump 50      pump power in % (POWER mode), 0 = off
module_pressure 9   pump pressure target in bar (PRESSURE mode, no flow limit), as a profile's pressure phase
module_valve 1      open (1) or close (0) the brew valve
module_step 9 4.6 1.48
                    the boiler's step response from an autotune (delay s, lag s, rise C/s), sent with the gains
module_alt 1        switch the alt relay (SSR2, PA8) on (1) or off (0), RelayControl index 1 as the display sends it
module_pings 0      stop (0) or resume (1) the pings and every command; keepalives and ACKs go on
module_log 1        subscribe to the controller's log over J1, as the module does (again at each link up and every
                    10 s); each line that arrives is logged as "j1 module: controller log: <line>"
module_status       print what it knows
```

## Files

| File | What it is |
|---|---|
| `blackpill_f411ce.repl` | The BlackPill, written out in full since stage 4b (a platform file cannot replace an entry it takes with `using`): the F411's peripherals from Renode's `stm32f4.repl`, the four models above, the DWT cycle counter and USART2's DMA request. |
| `gaggiuino_v3_sensors.repl` | The MAX31855 and ADS1015 models wired to their pins and bus. |
| `gaggiuino_v3_plant.repl` | The plant wired to the zero-cross input, the four outputs and the two sensor models. |
| `models/` | The C# models (above) and the MIT licence of the Renode code they build on. |
| `gaggimate_blackpill.resc` | Machine set-up: the platform, the SVD, flash erased to 0xFF, both images loaded once, the reset macro, switches released. |
| `run.sh` | Writes `setup.resc` (the models, the set-up above, the images and the log hooks), checks that it loads, and runs Renode headless. `fork/scripts/sim.sh stm32 run` and `stm32 test` call it in WSL2 or on Linux. |
| `tests/*.robot`, `tests/common.resource` | The Robot Framework suites and what they share, for `renode-test`, run by `fork/scripts/sim.sh stm32 test`. |
| `tests/j1.py` | J1 from the test's side, as Renode monitor commands (IronPython): frames, BEGIN/DATA/END from `slot.bin`, the expected answers. |
| `tests/module.py` | The module stand-in on J1 (above), also what `run.sh --heat` starts. |
| `upstream/` | The fixes offered to Renode, with links to its issues and pull requests. |

## Known gaps

- Since stage 4b: a CPU write to flash while the flash interface is locked lands unchecked (the chip ignores it and sets
  PGSERR): checking every write would route every data read from flash through the bus too, which made the boot four
  times slower. Writes with the interface unlocked, the only ones the firmware makes, are checked.
- The APB timers and the UARTs keep the frequencies the platform file gives them (96 MHz timers); only SysTick, the DWT
  and the CPU follow the clock. The application sets 96 MHz before it starts TIM3, and the bootloader uses no timer.
- The watchdog's LSI is the typical 32 kHz; the chip's runs anywhere from 17 to 47 kHz.
- Limits that stay (stage 3, G8 and G9): flash reads do not stall during an erase, and timing is one instruction per clock,
  with no wait states or bus contention. USB is placeholders only (G7).
- Since stage 4c: the plant is plausible, not calibrated. The boiler is a single heat store with no lag between element,
  water and thermocouple (the machine has about 9 s of dead time, L-167), so the simulated overshoot is the
  controller's, not the machine's. No water tank, steam, puck that changes during a shot, or scale. The pump's duty is the
  share of time PSM holds its gate high; the triac's own timing is not modelled.
- `module.py` stands in for the module's protocol side only: no Wi-Fi, web UI, profiles or brew process, and fixed gains.
