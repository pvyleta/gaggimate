# The fork's own files

This fork of [jniebuhr/gaggimate](https://github.com/jniebuhr/gaggimate) runs GaggiMate on a Gaggiuino PCB v3, with no
change to its hardware or cables: the controller on the board's STM32F411 BlackPill, and the display firmware on a generic
ESP32-S3 N16R8 headless module wired to J1. Everything the fork adds lives in this folder, apart from the few hooks that
have to sit in upstream's files (behind a `GM_*` or `GAGGIUINO_V3` build flag, except what
[ADR 35](docs/adr/0035-generic-display-hooks-need-no-build-flag.md) allows in the display code) and fixes of upstream bugs, which stay where upstream would take
them.

| Folder | What it holds |
|---|---|
| [`stm32/app/`](stm32/app/) | The STM32 controller's main and the code behind its hooks, built in place of `src/controller/` |
| [`stm32/lib/`](stm32/lib/) | The STM32 port as four PlatformIO libraries: `board` (the V3 board's config and outputs), `compat` (stand-ins for the ESP-IDF and Arduino-ESP32 APIs), `runtime` (fail-safe, task watchdog, fault traps, post-mortem, diagnostics, logs, slots) and `boot` (the slot and update logic the controller shares with the bootloader and the host tests) |
| [`stm32/bootloader/`](stm32/bootloader/) | The BlackPill's bootloader: trial boot, revert, and updates over J1. A program of its own, built as a library so that it can live here |
| [`display/`](display/) | The code behind the module's own features: the controller's log over Wi-Fi, the controller update at start (which holds the startup mode until it is done), the rollback of a module image that does not come up healthy, the reason for the last restart, the Temperature Offset that fades with temperature, the heater-rise window from the machine profile, and the drinks store |
| [`wide/`](wide/) | The driver of [the wide display](docs/hardware/wide-display.md): its panel, touch and J1 pins |
| [`ui-wide/`](ui-wide/README.md) | The wide display's screens: an EEZ Studio project and the code generated from it |
| [`lib/`](lib/) | Libraries for both boards: `gm_hooks` (the hooks in upstream's controller code), `gm_j1` (the fork's J1 formats) and `gm_update` (which releases may be installed) |
| [`platformio.ini`](platformio.ini) | The fork's envs, read by the project's `platformio.ini` through `extra_configs` |
| [`sim-stm32/`](sim-stm32/README.md) | The BlackPill in Renode, with the machine around it, and its Robot tests |
| [`scripts/`](scripts/) | `bench/` (the live machine over Wi-Fi), `build/` (PlatformIO hooks and images), `ci/`, `dev/` (checkout set-up, reviews), `release/`, and `sim.sh` with `sim_tests/` (both simulators) |
| [`testbench/`](testbench/README.md) | Upstream's controller firmware with a simulated machine on an ESP32-S3-Zero, paired with upstream's headless display |
| [`web-tests/`](web-tests/) | The web UI's browser tests, with Playwright against a mocked machine |
| [`site/`](site/README.md) | The install guide for Gaggiuino owners, published on [GitHub Pages](https://pvyleta.github.io/gaggimate/) |
| [`docs/`](docs/) | The fork's documentation; start at [its README](docs/README.md) |

The fork's native test suites are in `test/fork/`, because PlatformIO reads tests from one folder. `AGENTS.md`, `CLAUDE.md` and `.github/` stay in the root, where the tools look for them. Work is
tracked in [GitHub Issues](https://github.com/pvyleta/gaggimate/issues).
