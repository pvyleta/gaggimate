# 35. Generic hooks in upstream's display files need no build flag

- **Status:** Accepted; amends [ADR 28](0028-the-fork-own-files-live-under-fork.md)
- **Date:** 2026-12-10
- **Decided by:** Proposed by the agent doing #232; the owner accepts it by merging that pull request

## Context

ADR 28 and AGENTS.md hard rule 3 keep the fork's changes to upstream's files behind `GM_*` and `GAGGIUINO_V3` flags.
#232 turns the module's controller log and controller update into display plugins, so that upstream's files lose their
`#if` blocks for them ([ADR 16](0016-the-fork-code-at-upstream-bar.md) wants fewer). The plugins need a few places to
hook in, and the update sends through upstream's `UartOtaSender`. Putting each of these behind a flag would bring the
`#if` blocks back.

## Decision

A change to upstream's **display** code may go without a build flag when it is generic (it names no fork feature) and
the stock display firmware behaves as before. These are such changes:

- `Controller::setAutomaticMode()` and the events `controller:mode:automatic`, `controller:link:setup` and
  `webui:server:setup`, which do nothing without a listener;
- `UartOtaSender`'s `request()`, `transfer()` and `abort()`, with `run()` built on `transfer()`; `begin()` returns whether
  it could; its answer queue keeps up to 200 B of each answer instead of 6;
- since 2026-12-23 (PR 412, for the wide display of [ADR 47](0047-a-wide-touch-display-replaces-the-module.md)):
  `FrameChange` and `Driver::animateNextFrame()`, which `DefaultUI::loop()` calls when the screen or the profile changes and
  which does nothing unless a driver overrides it;
- since 2026-12-26 (PR 518, for screens that follow the finger): `DefaultUI::onSwipe()`, which replaces
  `slideToNextScreen()`, and the drag it runs in `DefaultUI::loop()`; `Driver`'s calls for a drag, a strip, a sheet and
  pixels pushed to the panel, with `FrameAnimation`, `FrameArea`, `StripSlide`, `SheetPull` and `DragResult`. A driver that
  overrides none of them changes screens at once, and builds without a screen leave the calls out;
- since 2026-12-26 (PR 539, to free 4 KB of internal RAM): `ShotHistoryPlugin::ioBuffer` is a vector in PSRAM, allocated in
  `setup()`.

These changes without a flag do show in the stock `display` image. They are fixes of upstream bugs, the first two from
PR 412:

- `DefaultUI::updateState()` redraws the whole screen when a process or the grinder starts or stops, because LVGL 8 does
  not redraw an image button that only changes its picture;
- `in_menu` follows the screen about to show (`targetScreen`), so that a new screen does not draw the wrong icon first;
- since 2026-12-26 (#541): `WebUIPlugin::serveWebAsset()` waits, 0.25 s at most for each piece of a file, for core 0's idle
  task when that is overdue (`src/display/util/IdleTurn.h`);
- since 2026-12-27 (#544): a settings save with `restart` restarts from `WebUIPlugin::loop()` 2 s later. In the handler, the
  restart came before the reply was sent, and the web UI showed "Saving failed";
- since 2026-12-28 (#556; from 2026-12-26 on the wide display only, #532): `setup()` lets `malloc()` take blocks of 256 bytes
  and more from PSRAM (`src/display/util/PsramWsBuffer.h`), so that a page load does not use up Wi-Fi's internal memory;
- since 2026-12-28 (#534): `WebUIPlugin` reads how full the storage is in a short task. LittleFS walks the whole file system
  for it, which held the main loop after each update check with a page open;
- since 2026-12-30 (#534): `WebUIPlugin` checks for updates in a short task. The check waits for GitHub, for 3 to 12 s in
  three readings, and held the main loop that long;
- since 2026-12-28 (#589): the start no longer waits for Wi-Fi before the controller link. After 10 s without a join the
  access point opens as before, and `HomeWifiRetry` keeps trying the saved network from there, which upstream does only at
  the next start;
- since 2026-12-29 (#597): while the access point is open, `WebUIPlugin::serveWebAsset()` redirects a request for a foreign
  host to `http://4.4.4.1/` (`src/display/util/CaptivePortal.h`). Upstream redirects a fixed list of paths, and a phone
  that checks for the internet on another path got the web UI's 404 page;
- since 2026-12-29 (#595): the access point opens on channel 1, 6 or 11, picked by a scan and by the noise, no longer always on
  the library's channel 1 (`src/display/util/ApChannel.h`);
- since 2026-12-29 (#599): the access point also opens when a home Wi-Fi that was joined stays away for a minute
  (`HomeWifiLoss` in `src/display/util/HomeWifiRetry.h`); upstream keeps trying the home Wi-Fi without end;
- since 2026-12-30 (#624): it opens as well when the home Wi-Fi is joined but the router leaves most questions unanswered for
  3 minutes, and closes only after the router has answered again (`HomeWifiUse`, `src/display/util/HomeWifiAnswer.h`). A
  joined network without a router address counts as one that answers.

Everything else stays as ADR 28 and hard rule 3 say. The controller's code is not covered: the stock `controller` binary
must stay identical.

## Consequences

The stock display images (`display`, `display-headless`, `display-headless-8m`) are no longer built from the same code
paths as before #232; CI builds them, and the display simulator's tests run upstream's behaviour on them. An upstream
merge that changes `UartOtaSender` has these additions to carry over.
