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

Try it in the simulator: `bash fork/scripts/sim.sh --wide run --headless`, or `--wide shot FILE`
([testing.md](../docs/development/testing.md) section 3).
