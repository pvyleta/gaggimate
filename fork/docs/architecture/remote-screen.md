# The display's screen over Wi-Fi

A test can read what the wide display shows, and in a bench build put a finger on it, over the display's web server. So a
check of a screen needs no eyes and no hand at the machine. This doc says which builds have it, what the display serves,
how a frame and a touch are taken, and the limits. It is for anyone testing the display or changing this code
([#627](https://github.com/pvyleta/gaggimate/issues/627)). The commands are in
[the bench README](../../scripts/bench/README.md).

## 1. Which builds have it

| Flag | What it adds | Envs |
|---|---|---|
| `GM_REMOTE_SCREEN` | reading: the texts, the picture, the build | `display-wide-191`, `display-wide-191-touch`, `display-sim`, `display-sim-wide` |
| `GM_REMOTE_TOUCH` | a remote finger | `display-wide-191-touch`, `display-sim`, `display-sim-wide` |

Reading is in the build that runs on the machine: it changes nothing on the screen and nothing in the machine. The finger
is not. It presses what a finger would, Start and Steam too, and the display's web server asks for no password, so a build
with it stays a bench build: on the machine the rules for a command that heats or pumps hold for every tap
([the bench README](../../scripts/bench/README.md)), and a normal build goes back on after the test. The module without a
screen and the stock envs have neither flag.

Reading gives away nothing new. The display shows its own network's password on some screens, and `GET /api/settings`
already returns that password and the home Wi-Fi's to anyone who reaches the web server.

## 2. What the display serves

| Call | Answer |
|---|---|
| `POST /api/display/capture` | `{"id": N}`: a frame is taken within 30 ms |
| `GET /api/display/ui?id=N` | what frame N shows, as JSON; 202 until it is taken |
| `GET /api/display/screenshot?id=N` | frame N as a BMP (16 bits a pixel, rows from the top); kept for a minute |
| `POST /api/display/record?ms=N` | records what every frame shows for N ms (3 s unless said, 15 s at most) |
| `GET /api/display/record` | `{"recording": false, "frames": [...]}`: the frames recorded, each as `ui` gives one |
| `GET /api/display/info` | version, build time, the image's hash (`elfSha256`), the slot it runs from, the panel's size, whether it takes a touch |
| `POST /api/display/tap?x=&y=[&tox=&toy=][&ms=]` | a finger down at (x, y), moving to (tox, toy) in `ms`, then up. 80 ms for a tap and 250 ms for a swipe unless `ms` says otherwise, 5 s at most |

Without `id`, `ui` and `screenshot` answer with the last frame taken.

`ui` lists objects in the order LVGL draws them, so a later one lies over an earlier one:

```json
{"id": 3, "ms": 81234, "width": 536, "height": 240, "objects": [
{"layer": "top", "type": "obj", "d": 6, "x": 6, "y": 39, "w": 122, "h": 122, "press": true, "covers": true},
{"layer": "top", "type": "label", "d": 6, "x": 0, "y": 159, "w": 138, "h": 31, "text": "Espresso"}
]}
```

Listed are texts (`label`), pictures (`img`), bars, arcs and switches with their `value` or `checked`, what answers a
press (`press`) and what hides the things under it (`covers`: an opaque background). `x`, `y`, `w` and `h` are the part
on the panel. `d` is the depth in the tree: objects drawn in one group share it. `opa` and `textOpa` appear when the
object is not fully opaque, as during a fade. `layer` is `screen` (the EEZ screen), `top` (the drinks screens) or `sys`.

The drinks screens lie over the EEZ screen, whose texts are still in the list. `gm.py` marks each object `shown`: false
when a later object with `covers` lies over its middle.

## 3. How a frame is taken

`remote_screen::begin()` starts an LVGL timer on the UI task (`DefaultUI::setupPanel()`). The web server's handlers run
on another task and only raise the number of the frame asked for. The timer sees it, puts its own function in the place of
the driver's `flush_cb`, marks the screen and both layers for redrawing, draws at once (`lv_refr_now()`) and then reads the
objects into the JSON. Its function copies what LVGL hands the driver and then calls the driver. Drawing moves the
animations on and lays the objects out, and no other code runs between the drawing and the reading, so the texts and the
picture are of one moment.

The objects are read in the timer and not in the flush, because the flush runs deep in the UI task's small stack.

The picture is what LVGL drew, not what the panel shows. They differ while the wide display's driver moves pictures by
itself: a sheet pulled by the finger, a drinks row or a screen sliding (`WideDriver::pullSheet()`, `slideStrip()`,
`slideSheet()`, `playChange()`). A capture during such a move waits for it, since the move holds the UI task.

A picture is a quarter of a megabyte of PSRAM, held for a minute after it was taken.

### 3.1 The recorder

A screen that shows for one frame is gone before a capture can ask for it. The recorder keeps what every frame showed:
LVGL calls `monitor_cb` after each frame it has drawn, and while a recording runs the objects are read there and kept if
they differ from the frame before. The first frame is what showed as the recording began. It ends after its time, after 64
frames or 512 KB. `gm.py display record --tap-text Water` lists the frames between the pull-down menu and the water
screen. In the simulator, before the fix of [#612](https://github.com/pvyleta/gaggimate/issues/612), the drinks were among
them for one frame (VERIFIED there, 2026-12-30); since the fix the recording goes from the menu to the water screen.

It keeps texts, not pictures, and like a capture it sees what LVGL drew, not the driver's own moves.

## 4. How a touch is taken

On the wide display the finger is put in below everything that reads the touch chip: `WideDriver::readTouch()` asks
`remote_screen::RemoteTouch` first. The touch guard, the reads that follow a finger during a drag and the watcher task all
see it as they see a real finger. In the simulator it lands
on the simulator's own touch (`SdlDriver::tap()`), as `POST /sim/tap` does.

## 5. Telling builds apart

Two builds can carry one version text: a bench build is stamped with the running controller's version so that the
controller stays as it is. `elfSha256` is the hash of the image's ELF file, which the build writes into `firmware.bin`.
`gm.py display info --image firmware.bin` reads it from the file and exits 0 only when the display runs that image. `slot`
says which of the two app slots runs: a load over USB into the other one changes nothing that runs.

## 6. Limits

- BENCH, open: nothing of this has run on a real display yet (2026-12-30). To check there: a capture while idle and during
  a shot (the UI task's stack, the time a capture takes), the picture against the panel, `info` against a known image, and
  with the touch build a tap, a swipe down, a swipe along the row and a swipe up from a brew screen.
- A text drawn as a picture is not listed: the drinks row while it slides is one picture of itself.
- `covers` knows opaque backgrounds only. A picture over a text does not mark it as covered.
- The simulators `display-sim` and `display-sim-wide` have no panel driver, so the moves of section 3 are not in them.
  `display-sim-wide-panel` runs the wide display's driver on a stand-in panel and records what it shows
  ([testing.md](../development/testing.md) section 3.1). The touch chip and the panel's own timing stay the device's
  alone.
