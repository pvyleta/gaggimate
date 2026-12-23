# The wide display's UI

The UI for the LilyGo T-Display-S3 AMOLED 1.91" (536 × 240), the wide display that replaces the module on J1
([ADR 47](../docs/adr/0047-a-wide-touch-display-replaces-the-module.md)). It is a second EEZ Studio project next to
upstream's `eez-ui/gaggimate.eez-project`, and upstream's `DefaultUI` drives it.

| File | What it is |
|---|---|
| `gaggimate-wide.eez-project` | The EEZ Studio project. Edit it in EEZ Studio 0.29.0. |
| `eez/` | The code EEZ Studio generates from it. Never edit it by hand. |
| `DefaultUIWide.cpp`, `actions_wide.cpp`, `WideUiFirst.h` | Build upstream's `DefaultUI.cpp` and `actions.cpp` against `eez/` in place of upstream's generated code. |

After a change to the project, run `bash fork/scripts/dev/build_wide_ui.sh` and commit the project and `eez/` together.

The project must keep upstream's screens, variables and actions, with the same names; only the widgets and their layout
may differ. CI checks this (`fork/scripts/ci/check_wide_ui.py`). When an upstream merge changes upstream's project, make
the same change in this one. Widgets that `DefaultUI.cpp` names must exist here too, or the wide build fails.

## Layout

Screen coordinates, 536 × 240, origin top left. Keep new widgets to these places.

| What | Where |
|---|---|
| Temperature bar, its reading and icon | left column, x 0–52; a thin line on the bar's outer side rises to the target; the pressure bar's the same |
| Pressure bar, its reading and icon | right column, x 484–536 |
| Status bar | top, centre line y 12: warnings left, Wi-Fi, Bluetooth and update icons then the clock right (in `dials`, so on every screen with the bars) |
| Screen content | the middle, x 52–484, in a container that is neither clickable nor opaque (it must not cover the dials' icons) |
| Screen title | (56, 28), under the status bar |
| Setter rows (steam, water, grind, brew adjust) | minus x 92, icon x 144, value x 220, plus x 306 |
| Action button (start, pause, done, select, accept) | centre (430, 112), inside an 84 px ring |
| Menu or standby icon | centre (268, 212) |
| Menu's info and power buttons | (80, 204) and (456, 204); the standby screen's finger sits where power is |
| Profile picker | the profile's card (104–268) between arrows at x 78 and 290, select at the action button's place; the card's centre is level with it and the name sits under the card |

The bars are `lv_bar` objects with the round display's gauge names (`tempGauge`, `pressureGauge`), so `DefaultUI`, which
animates only `lv_meter` objects, leaves them to the project's bindings.

Try it in the simulator: `bash fork/scripts/sim.sh --wide run --headless`, or `--wide shot FILE`
([testing.md](../docs/development/testing.md) section 3). The simulator also takes taps and pictures over HTTP:
`POST /sim/tap?x=430&y=112` (add `&tox=&toy=` for a swipe) and `POST /sim/screenshot` (answers with a BMP).

The machine's build is `display-wide-191` ([wide-display.md](../docs/hardware/wide-display.md)).

Try it on the board itself, on a PC's USB and never on the machine: `python -m platformio run -e display-wide-demo -t upload
--upload-port <port>`. It runs on the simulator's made-up controller and has no link to a real one. It logs each touch.

`screenshots/` holds a picture of each screen from the simulator, for review.
