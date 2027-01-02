# 47. A wide touch display replaces the module, laid out in a second EEZ project

- **Status:** Accepted; amends ADRs 10 and 11
- **Date:** 2026-12-15
- **Decided by:** Owner, in [#369](https://github.com/pvyleta/gaggimate/issues/369) (2026-12-15)

## Context

[ADR 11](0011-goal-a-drop-in-software-swap.md) kept the hardware unchanged, with the headless module
([ADR 10](0010-display-the-owner-generic-esp32-s3.md)) as the display board and no screen. The owner wants a screen on
the machine front, and prefers a wide bar to upstream's round 480 × 480 panel. Options checked on vendor pages
(2026-12-12 and 2026-12-15): a 4.58" 320 × 960 RGB bar (Adafruit Qualia), Waveshare's 3.49" 640 × 172 bar, a 3.12"
256 × 64 monochrome OLED without touch, and LilyGo's T-Display-S3 AMOLED 1.91". The owner chose the last, in its touch
version (H681): an ESP32-S3 board with a 536 × 240 RM67162 AMOLED and capacitive touch (UNVERIFIED: vendor pages,
2026-12-15).

The board has its own ESP32-S3, so it can take the module's place on J1 rather than hang off it. The module's J1 wires
are loose on its pins ([module.md](../hardware/module.md) section 3.1), so the swap moves four wires.

Upstream's UI is an EEZ Studio project (`eez-ui/gaggimate.eez-project`) laid out for 480 × 480, whose generated code
`DefaultUI.cpp` drives through the widgets' names. At 536 × 240 every screen needs a new layout: the bar is about 20 mm
tall, as much as 180 px of the round screen (DERIVED from the vendors' sizes), so what the round screen stacks in rows
goes into columns. Two ways to build it were weighed:

- **A second EEZ Studio project**, laid out at 536 × 240, with the same widget names, variables and actions as
  upstream's. EEZ Studio is upstream's tool, the owner can move things in it visually, and since version 0.13
  `eezstudio --build-project` generates the code from the command line (under `xvfb-run` on a machine without a display,
  per eez-open/studio issue 340, UNVERIFIED here). Upstream's UI changes must be carried over to the second project.
- **Hand-written LVGL code** under `fork/`. No EEZ Studio, but nobody can edit the screens visually, and upstream's UI
  changes must be carried over by hand all the same.

## Decision

**The LilyGo T-Display-S3 AMOLED 1.91" touch (H681) replaces the headless module on J1.** This is a cable change that the
owner decided; it amends ADR 11 for this one swap. The other hardware stays as it is.

**The wide layout is a second EEZ Studio project** next to upstream's, with the same widget names, variables and actions,
so that `DefaultUI.cpp` drives both. Its generated code is committed, as upstream's is, and rebuilt with EEZ Studio's
command-line build. Temperature and pressure show as vertical bars on the two sides, after the owner's mocks
(<https://claude.ai/artifact/Xwgo3MKJnRy37XzAQFbaiy>).

## Consequences

- The work is split into the sub-issues of #369: the simulator, the layout, the env and driver, the bench bring-up and the
  release. Until the release, the machine keeps the headless module and its builds. (2026-12-26: the display went
  on the machine before the release, [#374](https://github.com/pvyleta/gaggimate/issues/374).)
- The wide display gets its own env; the stock envs and `display-headless-n16r8` build as before.
- An upstream merge that changes the UI project also needs the change in the wide project. A check that the two projects
  name the same widgets would catch a miss.
- The board's pins for J1 and its power from J1's 5 V are in [wide-display.md](../hardware/wide-display.md)
  ([#373](https://github.com/pvyleta/gaggimate/issues/373)). Moving the wires happens with the machine unplugged at the
  wall, by the owner ([#374](https://github.com/pvyleta/gaggimate/issues/374)).
