# Sources for the hardware and the firmware

## 1. Sources

| Short name | Repo and ref | SHA | Licence | Used for |
|---|---|---|---|---|
| `gm` | `jniebuhr/gaggimate` @ `master` | `459b16f` (2026-11-23) | CC BY-NC-SA 4.0 (stated in `README.md`; GitHub API reports none) | Firmware |
| `ch` | `banoz/CoffeeHat` @ `HEAD` | `47d08f2` (2025-10-02) | CC0-1.0 (GitHub API) | GaggiaBoard V3 README and Eagle schematic |
| `gg-legacy` | `Zer0-bit/gaggiuino` @ `release/stm32-blackpill` | `bddc57a` (2024-09-28) | Not read on this branch (it has a `LICENSE` file; the `main` one is CC BY-NC 4.0) | Legacy STM32 firmware: pins, ADC class, zero-cross edge |
| `gg-main` | `Zer0-bit/gaggiuino` @ `main` | `6d5594e` (2025-04-18) | CC BY-NC 4.0 (`LICENSE`) | Confirms what the main branch contains |

Not pinned, read on 2026-12-05: `docs.gaggimate.eu`, the Gaggiuino docs repo
`GAGGIUINO/gaggiuino.github.io`, the third-party loader `a4vgx7b2M/gaggiuino-esp32-loader`
(README and issue #22). Read on 2026-12-06: the STM32duino core and board file installed by
`ststm32@20.1.0` under `%USERPROFILE%\.platformio`. Search-engine snippets are marked
UNVERIFIED throughout.

Not read: `gaggimate/parts` (GaggiMate's hardware files), the GaggiaBoard V3.1 and V4
schematics, the closed-source current Gaggiuino firmware.

## 10. Resources

- GaggiMate: https://github.com/jniebuhr/gaggimate, docs at https://docs.gaggimate.eu
- GaggiaBoard V3 hardware (CC0): https://github.com/banoz/CoffeeHat
- Gaggiuino: https://github.com/Zer0-bit/gaggiuino (source on `release/stm32-blackpill`),
  docs repo https://github.com/GAGGIUINO/gaggiuino.github.io
- Third-party Gaggiuino ESP32 loader and the owner's build log:
  https://github.com/a4vgx7b2M/gaggiuino-esp32-loader (issue #22)
