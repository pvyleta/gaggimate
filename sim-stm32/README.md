# BlackPill sim (SQ-07)

The fork's STM32 controller on the PC: the real bootloader (`env:stm32-bootloader`) and the real slot A image
(`env:controller-stm32-blackpill-a`, the `slot.bin` the module carries) boot unchanged on a simulated STM32F411 in
[Renode](https://renode.io) 1.17.1, with models of the two sensors the boot check looks for. No firmware change: the
controller log comes from a CPU hook on `gm_remote_log_append()`, which every `gm_log` line passes through.

Since stage 4b the flash interface, the reset flags, the watchdog, the DMA and the clocks behave like the chip's where a
controller update depends on them (four C# models in `models/`, below), so the bootloader's update mode can be tested
here: the tests send it a whole image over J1 and it installs it.

Background and limits: [side-quests/SQ-07-simulate-the-machine.md](../side-quests/SQ-07-simulate-the-machine.md) (stage 4)
and the stage 3 report, [side-quests/SQ-07/stage-3-feasibility.md](../side-quests/SQ-07/stage-3-feasibility.md).
"Sim-tested" is never "verified on the machine" (AGENTS.md, hard rule 7).

## Run it

From Git Bash in any checkout under `C:\` (WSL2 with Ubuntu, set up once with `bash scripts/sim.sh setup`):

```bash
bash scripts/sim.sh stm32 run --for 30   # build both images on Windows, boot them in Renode in WSL2 for 30 s virtual time
bash scripts/sim.sh stm32 run            # the same, until Ctrl+C or: bash scripts/sim.sh stm32 stop
bash scripts/sim.sh stm32 test           # every Robot suite in tests/ (renode-test); non-zero exit if one fails
bash scripts/sim.sh stm32 test sim-stm32/tests/flash.robot   # one suite
```

- The first `run` or `test` installs Renode 1.17.1 (the Linux portable build, checksum-pinned, in `~/.local/opt` inside
  WSL) and a Python venv for `renode-test` (`~/.venvs/renode`). `bash scripts/sim.sh stm32 setup` does only that.
- The images are built by Windows PlatformIO through WSL interop, as the web UI is, so they carry the checkout's real
  version. `--no-build` skips the build.
- Each run writes a folder under `~/.cache/gm-sim/<checkout>/stm32-runs/` (`latest` links to the newest one; the script
  prints the path as Windows sees it): `controller-log.txt` (every `gm_log` line and the hook marks, stamped with virtual
  time), `renode.log`, `renode-console.txt`, and the generated `setup.resc` and `run.resc`.
- `--j1 PORT` puts J1 (USART2) on a TCP server socket; `j1_probe.py PORT SECONDS` counts the frames that arrive.
- `--monitor PORT` opens Renode's monitor on a telnet port (prompt `(blackpill)`). The ADS1015 model is `i2c1.ads1015`,
  with its inputs in volts as properties `Ain0` to `Ain3`. The MAX31855 model sits on no bus (`@ none`), so the monitor
  cannot reach it by name yet, whatever its source comment says; stage 4c's plant has to fix that.
- `run.sh` downloads Renode's STM32F40x register descriptions (SVD) once, checks them against a pinned SHA-256 and keeps
  them in `~/.cache/gm-sim/`; the stock platform file fetched them at every load, with no time limit.
- One BlackPill sim runs at a time (`stm32 status`); it does not conflict with `display-sim`.

## The tests

`tests/*.robot`, run by `stm32 test` (2026-12-08: 6 suites, 19 tests, all passing, 115 s on a quiet PC; T-61 added
`fault_traps.robot`, 7 tests, which boots a test-fault slot A image that `stm32 test` builds into `.pio/build-faulttest` and
reads the post-mortem record from the hook at `gm_postmortem_boot`). Timeouts
are virtual time, so the results do not depend on the PC's load. The tests take values and times from the lines the
hooks log: `RCC_CSR` at the bootloader's first instruction, BKP18R and BKP19R at the application's, and the virtual time
at the end of every line (` t=<seconds>`, read with `Time Of`). They never read firmware state after a log tester pause,
which lands at the end of a quantum, or not at all when the line was already logged. The tests that need J1 use
`tests/j1.py`, a small stand-in for the module's update sender (BEGIN, DATA, END framed as `UartFraming.h` frames them),
checked against the bytes `test/test_frozen_link` records.

| Suite | What it checks, on the real images |
|---|---|
| `boot.robot` | Boot to "Initialization done", then the 20 s link-loss stop. |
| `flash.robot` (G1) | The bootloader installs the real image sent over J1 into a slot full of junk: every sector of slot A erased once, nothing left past the image, the new image boots on trial; the first erase holds BSY for 250 ms. A write over unerased flash reads back wrong and the bootloader refuses the chunk. Injected erase and program faults each reach the bootloader as the matching refusal. A reset halfway through an erase leaves the sector half erased. |
| `reset_flags.robot` (G2) | Power-on flags reach BKP18R and RMVF clears them. A hung application is reset by the watchdog with IWDGRSTF, and the bootloader counts the failed trial in the slot header. |
| `dma.robot` (G3) | The J1 helper against the frozen bytes. The update mode receives 12,285 bytes and then a frame across the end of its 4 KB DMA ring, and answers it. |
| `models.robot` | The models' edge cases through register accesses from the monitor, not through the firmware: the keys unlock the flash and writing LOCK relocks it, a reset mid-program leaves the word as it was, a store during BSY keeps the first store's error, an erase set to fail erases nothing when a reset cuts it short, the monitor helpers refuse ranges outside flash, a locked watchdog write changes nothing, the PLL locks only with its input oscillator on. |
| `clocks.robot` (G4) | 16 MHz out of reset, 96 MHz in the application, 25 MHz in the update mode, which gives up after 30.0 s of virtual time and resets with SFTRSTF. |

## The models

C# files that Renode compiles at load time (`run.sh` includes every `models/*.cs`). The four `GaggiF411*` models start from
Renode's own (MIT licence, `models/LICENSE-renode-MIT.txt`); each file's header says what it changes and what it leaves out.

| Model | Replaces | What it adds |
|---|---|---|
| `GaggiF411Flash.cs` (`flash_controller`) | `STM32F4_FlashController` | The F411's sector table; BSY for the datasheet's typical erase and program times in virtual time; CPU writes checked for PG, PSIZE, row and write protection, and AND-only (a write over unerased flash reads back wrong, no flag); the chip's error flags; fault injection; a reset during an erase leaves the sector torn. |
| `GaggiF411Rcc.cs` (`rcc`) | `STM32F4_RCC` | Reset flags as the chip keeps them (power-on, pin, software, watchdog; RMVF clears them); SYSCLK from CR/PLLCFGR/CFGR, with SysTick, the DWT and the CPU's instruction rate following HCLK. |
| `GaggiF411Iwdg.cs` (`iwdg`) | `STM32_IndependentWatchdog` | Resets through the RCC, which sets IWDGRSTF first. |
| `GaggiF411Dma.cs` (`dma1`, `dma2`) | `STM32DMA` | Circular mode; EN cleared at the end of a normal transfer; a stream starts from its programmed addresses. |
| `GaggiMax31855.cs`, `GaggiAds1015.cs` | (none) | The boot check's two sensors; temperatures and voltages are properties, settable from the monitor. |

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
```

## Files

| File | What it is |
|---|---|
| `blackpill_f411ce.repl` | The BlackPill, written out in full since stage 4b (a platform file cannot replace an entry it takes with `using`): the F411's peripherals from Renode's `stm32f4.repl`, the four models above, the DWT cycle counter and USART2's DMA request. |
| `gaggiuino_v3_sensors.repl` | The MAX31855 and ADS1015 models wired to their pins and bus. |
| `models/` | The C# models (above) and the MIT licence of the Renode code they build on. |
| `gaggimate_blackpill.resc` | Machine set-up: the platform, the SVD, flash erased to 0xFF, both images loaded once, the reset macro, switches released. |
| `run.sh` | Writes `setup.resc` (the models, the set-up above, the images and the log hooks) and runs Renode headless. `scripts/sim.sh stm32 run` calls it in WSL2. |
| `tests/*.robot`, `tests/common.resource` | The Robot Framework suites and what they share, for `renode-test`, run by `scripts/sim.sh stm32 test`. |
| `tests/j1.py` | J1 from the test's side, as Renode monitor commands (IronPython): frames, BEGIN/DATA/END from `slot.bin`, the expected answers. |
| `j1_probe.py` | Connects to the J1 socket and counts the frames that arrive. |
| `upstream/` | The flash sector-table and DMA circular-mode fixes as patches for Renode, with issue texts. Not sent: the owner decides. |

## Fallback: Renode on Windows

The stage 3 trial ran Renode 1.17.1's Windows portable zip, unpacked under `%LOCALAPPDATA%\renode-sq06\renode`. If WSL2
is not available, build the two images in Git Bash and call `run.sh` directly; it finds that Renode and writes run
folders under `%LOCALAPPDATA%\renode-sq06\runs`:

```bash
export PYTHONUTF8=1
python -m platformio run -e stm32-bootloader -e controller-stm32-blackpill-a
sim-stm32/run.sh --for 30          # RENODE=/path/to/renode.exe to use another copy
```

On Windows `run.sh` prints the controller log when Renode exits rather than as it grows, and the Robot tests are not
wired up there. The stage 4b models have not been run on Windows.

## Known gaps

- Since stage 4b: a CPU write to flash while the flash interface is locked lands unchecked (the chip ignores it and sets
  PGSERR): checking every write would route every data read from flash through the bus too, which made the boot four
  times slower. Writes with the interface unlocked, the only ones the firmware makes, are checked.
- The APB timers and the UARTs keep the frequencies the platform file gives them (96 MHz timers); only SysTick, the DWT
  and the CPU follow the clock. The application sets 96 MHz before it starts TIM3, and the bootloader uses no timer.
- The watchdog's LSI is the typical 32 kHz; the chip's runs anywhere from 17 to 47 kHz.
- Limits that stay (stage 3, G8 and G9): flash reads do not stall during an erase, and timing is one instruction per clock,
  with no wait states or bus contention. USB is placeholders only (G7).
