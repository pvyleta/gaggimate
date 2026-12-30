#pragma once

// The screen read, and in a bench build touched, over the web server, so that a test needs no eyes and no finger at the
// display (GM_REMOTE_SCREEN, fork/docs/architecture/remote-screen.md):
//
//   POST /api/display/capture            asks for a frame, drawn anew within 30 ms; answers {"id": N}
//   GET  /api/display/ui?id=N            what that frame shows: its texts and what can be pressed, as JSON
//   GET  /api/display/screenshot?id=N    that frame as a BMP
//   GET  /api/display/info               which build runs, from which slot
//   POST /api/display/record?ms=N        records what every frame shows for N ms
//   GET  /api/display/record             the frames recorded, each as ui gives one
//   POST /api/display/tap?x=&y=[&tox=&toy=][&ms=]   a finger on the panel; only with GM_REMOTE_TOUCH
//
// ui and screenshot answer 202 until the frame is there. Reading changes nothing on the screen. A touch presses what a
// finger would, the pump's and the heater's buttons too, so it is not in the builds that run on the machine.

#ifdef GM_REMOTE_SCREEN

#include <cstdint>

class AsyncWebServer;

namespace remote_screen {

// On the task that runs LVGL, after the display driver is registered.
void begin();

// On the web server, before it starts.
void routes(AsyncWebServer &server);

// The driver's way to put a finger on its panel: from (x0, y0) to (x1, y1) in `ms`, 0 for the usual time.
using Touch = void (*)(int x0, int y0, int x1, int y1, uint32_t ms);
void touchWith(Touch touch);
// Puts that finger on the panel; nothing without a driver that takes one.
void touch(int x0, int y0, int x1, int y1, uint32_t ms);

} // namespace remote_screen

#endif
