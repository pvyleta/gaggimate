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
the same change in this one. One difference is on purpose: this standby screen has no "Pair new controller" button, as
the display's controller is on J1, not Bluetooth. Widgets that `DefaultUI.cpp` names must exist here too, or the wide
build fails.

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

## The drinks home

With `GM_DRINKS` the home is drawn in code (`drinks/`, #381): over the brew screen, below the status bar (y 26–240), on
LVGL's top layer. It shows when the machine idles in brew mode and hides on every other screen.

Text and icons are cream (`drinks_ui::cream()`), darker cream for second lines and hints, never white or grey; the EEZ
screens' dark themes get the same colours at the start. Every temperature on a screen is the status bar's number
(`DefaultUI::barDegrees()`), so that the two change together.

| What | Where |
|---|---|
| Warm-up number | centre (268, ~108), its line under it at y 196 and the progress line at y 214 |
| Drink buttons | 112 px rings at x 67, 201, 335, 469, centre y 100; the name from y 164 down, up to three lines |
| Badges | steam puff at the ring's top right, play at its bottom right |
| Gestures | sideways: the row follows the finger and settles on a column; down: the status sheet; up: nothing (no menu, #423) |
| Status sheet | pulled down by the finger; Standby, Flush, Steam, Water, Grind (with a grinder set up), Backflush, Descale (both ask first) and Wi-Fi (Info): 76 px rings, centre y 104, five in view; sideways: the row follows the finger and settles on a column, as the drinks do (`drinks/DrinksRow`), with a dot per button at y 216; it always opens on the first five; a tapped button's screen replaces the sheet with no drinks in between; an up arrow to close |

Coloured parts are drawn white and multiplied by one gradient layer (`LV_BLEND_MODE_MULTIPLY`). Fonts and icons are
generated: `python fork/ui-wide/drinks/tools/gen_assets.py` writes `drinks/assets/`; never edit those by hand. The
icons' and the steam mark's drawings are in `web/src/pages/Drinks/drinkIcons.json`, which the web UI's Drinks page draws too.
The drinks replace the number once the boiler is at its target and no boost holds shots (`fork/display/WarmUp.h`); they
fade in. While the group head still warms (#380, `fork/display/GroupView.h`), the status bar has one countdown,
Group warm in N min, once the warm-up estimates it after the boost (Warming up or Group warming before that): amber while
no shot is possible yet, green once one is (no hold, the boiler at its target). Start waits during the boost, and
afterwards a shot (or a drink's grind) asks first, Wait or Brew now.

With the module's boiler check (#470, `fork/display/GuardView.h`, needs `GM_BREW_GUARD`): a boiler above the shot's limit
shows the number again with TOO HOT and the time to the limit, and the status bar says Too hot to brew. On the brew
screen the boiler's temperature and the limit replace the target, and Start becomes Cool: after a question (steam wand
open into a jug; it shows the boiler and the target) cold water runs through the boiler on the cleaning programs' screen (temperature, target, a
bar, Stop) until it reaches the target, then a note says how it ended (OK). A boiler off its target asks before the
shot or the drink's grind, naming both temperatures, in place of the group's question. The sim's `/sim/boiler` sets the
mock's temperature.

A tap on a drink selects it and opens its brew screen (#394; one tap since 2026-12-24, the brew switch brews the selected one, marked with a play badge): the drink, its target weight
and temperature, and Start in the fourth column, labelled Brew or Grind by what the press will do. It slides down over the home; a swipe up (its arrow at the bottom) or a
minute untouched goes back to the drinks; a tap shows the profile's graph (`fork/display/ProfilePlan.h`: pressure and
flow, or the pump's power), which a tap or a swipe up closes. Start
or the brew switch brews it, and the screen carries on as the shot.

The shot (`drinks/DrinksShot`, #385) covers the home and upstream's status screen while a brew runs (not a flush or
other utility brew, nor a pump tool's run): the drink and its name in the first column, the weight in the centre with the time under it and
then the profile (one font size down when the line is too long; no pressure, Petr 2026-12-24), stop in the fourth column (it stops on the press, not the release), and the coffee rising from the bottom, on behind the status bar to the top of
the panel when the shot ends (weight against the target, else time against the profile). Afterwards a summary shows for
30 s (5 s for a drink that steams next, then the steam screen),
with a Graph button in the fourth column; leaving it goes back to the drinks, and the controller drops the shot once
the brew has settled (4 s after its end). What the graph draws is kept by `fork/display/ShotTrace.h`.

The drinks UI never shows upstream's menu (#423): every way to it leads to the drinks. Wi-Fi on the status
sheet opens Info (the web UI's QR code, the versions and the network); a tap or a swipe up leads back to the drinks. Past shots are in the web UI; the
display keeps no shot history. No other upstream screen shows either (`drinks/DrinksSystem`, `drinks/DrinksAsk`):
the start (`fork/display/StartScreen.h`: a cup that fills with the display, the network and the controller, until the next screen can show complete, standby with its time), standby, which is also the fault screen (a large dim clock; with upstream's status line, red for a fault, a smaller bright one; all of it moves a few pixels each minute against burn-in; the
same clock, with the boiler's temperature under it, covers the screen in use after ten minutes without a touch or a run, `fork/display/IdleClock.h`, and the heating's standby time does not depend on it), the
first start's welcome, until its Continue or the web's setup, Info, the cleaning programs (a flush: water rising behind the seconds left, and Stop; a backflush: its step, the time and Stop, and the drink comes back after it; the descale: one tank, its size in the web's Settings > Machine, less 15 %, through the steam wand in 300 ml portions with soaks between, then the question to rinse the tank, the rinse with the same amount of water and a 30 s pause for the pump after each portion, and Done or Rinse again; stopped, it also asks to close the wand, and the drink and its heat come back only after Done (#672); `fork/display/DescalePlan.h`; a descale started on the web runs upstream's program; a pump tool of the web UI: "Calibration in progress", "Cooling in progress" or "Tube fill in progress", and Stop, #645) and the
warning question have drinks versions; the profile picker leads to the drinks. The summary's graph is `drinks/DrinksGraph`: bar and ml/s on the left scale, the weight
(or pump %) on the right, seconds along the bottom.

Steam, Water and Grind from the sheet open their own screens in the drinks' look (`drinks/DrinksMode`, #423): the
mode's icon in the first column, its number in the middle (the temperature, coloured cold blue to warm amber as it
heats, the estimated ml of this pour while water runs, or the grind's seconds or grams), the target under it (a preset, set on the web: no minus or plus; after Stop, the ml poured beside it), and in the last column the steam's puff (a tap turns steam off and goes back to the drinks), or Start and Stop for water and the grind (Stop on the press, Start on a still tap). A swipe up stops what
runs and goes back to the drinks.

A drink can grind first (#424), when a grinder is set up: the first press (Start, the brew switch, the web) grinds,
showing only the weight, or the time when nothing weighs it; once it ends, Start is back and the next press brews. A
brew switch left on never brews: the switch acts only when it changes (`Controller::drinkGrindsNow()`).

Around the shot (`fork/display/DrinksPlugin`, #386): at start the default (first) drink is selected, so the machine heats
for it and the brew switch starts it. A steam drink switches to steam when its shot ends (shots under 7.5 s excepted)
and back to brew after 10 minutes.

### Pictures of every screen

```bash
python3 fork/ui-wide/drinks/tools/gallery.py    # Linux or WSL, about 2 minutes after the build
```

It builds the simulator, drives it through every drinks screen and state, and writes to `out/drinks-gallery/`: `index.html`
with all the pictures in it, one PNG a screen, and `all.png`. `--no-build` uses the last build; `--only STEP` retakes one group. It needs
PlatformIO, SDL2 (`libsdl2-dev`), Pillow 10.1 or later and `websocket-client`, and the web UI built once (`scripts/build_webui.sh`).
Run it after a change to a drinks screen. A new screen goes into the script's `SCREENS`, with a step that reaches it.
