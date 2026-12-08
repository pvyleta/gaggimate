# BlackPill sim (SQ-07)

The fork's STM32 controller on the PC: the real bootloader (`env:stm32-bootloader`) and the real slot A image
(`env:controller-stm32-blackpill-a`, the `slot.bin` the module carries) boot unchanged on a simulated STM32F411 in
[Renode](https://renode.io) 1.17.1, with models of the two sensors the boot check looks for. No firmware change: the
controller log comes from a CPU hook on `gm_remote_log_append()`, which every `gm_log` line passes through.

Background and limits: [side-quests/SQ-07-simulate-the-machine.md](../side-quests/SQ-07-simulate-the-machine.md) (stage 4)
and the stage 3 report, [side-quests/SQ-07/stage-3-feasibility.md](../side-quests/SQ-07/stage-3-feasibility.md).
"Sim-tested" is never "verified on the machine" (AGENTS.md, hard rule 7).

## Run it

From Git Bash in any checkout under `C:\` (WSL2 with Ubuntu, set up once with `bash scripts/sim.sh setup`):

```bash
bash scripts/sim.sh stm32 run --for 30   # build both images on Windows, boot them in Renode in WSL2 for 30 s virtual time
bash scripts/sim.sh stm32 run            # the same, until Ctrl+C or: bash scripts/sim.sh stm32 stop
bash scripts/sim.sh stm32 test           # the Robot tests in tests/ (renode-test); non-zero exit if one fails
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
- One BlackPill sim runs at a time (`stm32 status`); it does not conflict with `display-sim`.

## Files

| File | What it is |
|---|---|
| `blackpill_f411ce.repl` | The BlackPill: Renode's STM32F4 description with the F411's FPU, 512 KB flash, 128 KB SRAM, 96 MHz clocks, USART2 DMA request and the DWT cycle counter. |
| `gaggiuino_v3_sensors.repl` | The MAX31855 and ADS1015 models wired to their pins and bus. |
| `models/GaggiMax31855.cs`, `models/GaggiAds1015.cs` | The two sensor models (C#, compiled by Renode at load time). Temperatures and voltages are properties, settable from the monitor. |
| `gaggimate_blackpill.resc` | Machine set-up: load both images once, the reset macro, switches released. |
| `run.sh` | Writes `setup.resc` (the set-up above, the images and the log hooks) and runs Renode headless. `scripts/sim.sh stm32 run` calls it in WSL2. |
| `tests/*.robot` | Robot Framework tests for `renode-test`, run by `scripts/sim.sh stm32 test`. |
| `j1_probe.py` | Connects to the J1 socket and counts the frames that arrive. |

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
wired up there.

## Known gaps

Renode's stock flash controller, RCC (reset-cause flags, SysTick clock), IWDG and DMA (circular mode) differ from the
chip in ways a controller update would hit (stage 3, gaps G1 to G4). Stage 4b replaces them. Until then a run is good
for boot, logging and the application's own logic, not for the bootloader's update path.
