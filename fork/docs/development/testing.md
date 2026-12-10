# Testing

Which test a change needs is in AGENTS.md (Testing). This page says how to run the simulators, and how to re-check
the evidence the docs rest on.

## The simulators

- **Module side: the simulator.** `fork/scripts/sim.sh` runs upstream's `display-sim` (sim/README.md) in WSL2. It builds the
  real display firmware from your checkout, with a mock controller in place of the BlackPill, and serves the web UI,
  the `/api/` endpoints and `/ws` on `http://127.0.0.1:8080/`. Use 127.0.0.1, not `localhost`, which is slow from
  Windows (L-188). From Git Bash:
  - `bash fork/scripts/sim.sh run --headless` (start it in the background), then `bash fork/scripts/sim.sh wait`, then exercise
    the feature over HTTP and the WebSocket as on the live machine, or in the in-app browser. `bash fork/scripts/sim.sh stop`
    when done.
  - `bash fork/scripts/sim.sh shot <file.png>` saves the simulated touchscreen; `status`, `reset` (deletes `sim_data/`) and
    `build` also exist. Always pass `--headless` to `run`, or a window opens on the owner's screen.
  - One simulator at a time, on port 8080, so sessions take turns: `run` and `shot` build, then queue for up to 30
    minutes. **Talk to port 8080 only after `wait` has succeeded**; until then it may be another checkout's simulator.
    If `wait` fails, test nothing and read `run`'s output. A failed `wait` leaves `run` queued, and it would take the
    simulator later: `wait` again, or `stop` to cancel it. `run` refuses while this checkout's own simulator runs, and
    `wait` then succeeds on that older build: `stop` first. `status` shows who holds it and who is queued. `stop` leaves
    other checkouts' simulators alone: never use `stop --force` on another session's. A checkout with an older `sim.sh`
    neither queues nor spares others on `stop`.
  - If the sim does not build with your change, fix it inside `sim/` or behind `GAGGIMATE_SIM`, never in the stock envs.
  - `bash fork/scripts/sim.sh test` (in the background, about 3 minutes) runs the black-box tests in `fork/scripts/sim_tests/` on
    a simulator of its own with an empty state: the regression check for the display firmware, which CI also runs (job
    `sim`). `bash fork/scripts/sim.sh test --upstream` runs the same tests against upstream's firmware: a test that fails on
    the fork but passes there is a regression the fork brought in. A display feature that the sim can reach gets a test
    there, marked `@fork_only` (T-85). `gm.py --host 127.0.0.1:8080` drives the simulator like the machine.

- **Controller side: the BlackPill sim.** `bash fork/scripts/sim.sh stm32 test` runs the Robot tests in
  `fork/sim-stm32/tests/` against the real bootloader and slot A image in Renode: name a `.robot` file to run only
  that one, `--jobs N` to run N files at once, `--slow` to add the tests tagged `slow`. How it works, the CI shards and
  the nightly run: [fork/sim-stm32/README.md](../../sim-stm32/README.md).

## 7. How to re-check the evidence

Pinned commits (full SHAs):

| Repo | SHA |
|---|---|
| `jniebuhr/gaggimate` (`master`) | `459b16fcb5ec35d0652d3036f5bf4049be7865c2` |
| `banoz/CoffeeHat` (`HEAD`) | `47d08f2ea9fd151b9f994b2859b9594ec646e6f3` |
| `Zer0-bit/gaggiuino` (`release/stm32-blackpill`) | `bddc57a63552b921a9f54024e41bc04965fa8dd8` |
| `Zer0-bit/gaggiuino` (`main`) | `6d5594ede5fe674a9756a2af6e803ab3d873c1b1` |

Fetch the V3 schematic and README at the pinned commit:

```bash
SHA=47d08f2ea9fd151b9f994b2859b9594ec646e6f3
B=https://raw.githubusercontent.com/banoz/CoffeeHat/$SHA/Hardware/GaggiaBoard_V3
curl -sL -o GaggiaBoard_V3.sch $B/EAGLE/GaggiaBoard_V3.sch
curl -sL -o README_v3.md       $B/README.md
```

The `.sch` is Eagle XML. List which nets touch the BlackPill (U1):

```python
import sys, xml.etree.ElementTree as ET
sys.stdout.reconfigure(encoding="utf-8")   # needed on Windows (cp1252 console)
root = ET.parse("GaggiaBoard_V3.sch").getroot()
nets = {}
for sheet in root.findall("drawing/schematic/sheets/sheet"):
    for net in sheet.findall("nets/net"):
        for seg in net.findall("segment"):
            for pr in seg.findall("pinref"):
                nets.setdefault(net.get("name"), set()).add((pr.get("part"), pr.get("pin")))
for name, pins in sorted(nets.items()):
    if any(p[0] == "U1" for p in pins):
        print(name, sorted(pins))
```

Gaggiuino legacy firmware facts (ADC class, zero-cross edge, pins):

```bash
SHA=bddc57a63552b921a9f54024e41bc04965fa8dd8
B=https://raw.githubusercontent.com/Zer0-bit/gaggiuino/$SHA
curl -sL $B/src/pindef.h
curl -sL $B/src/peripherals/pressure_sensor.cpp | head -20
curl -sL $B/src/peripherals/pump.h | grep -n ZC_MODE
```

GaggiMate facts are in this checkout: see the files and functions that gaggimate.md names.
The BlackPill clock facts (L-139) are in the STM32 core under
`%USERPROFILE%\.platformio\packages\framework-arduinoststm32\variants\STM32F4xx\F411C(C-E)(U-Y)\`.

## Facts to fold in (from the architecture docs' cleanup, #209)

Moved here on 2026-12-10 as they were recorded; this doc's own cleanup folds them into its text.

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
