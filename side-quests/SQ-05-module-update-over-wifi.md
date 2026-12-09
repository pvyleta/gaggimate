# SQ-05: Update the module over Wi-Fi

| | |
|---|---|
| Status | in progress (stages 0 to 2 done 2026-12-08: option D, LEDGER D-17; the first release is on the module, L-179) |
| Opened | 2026-12-08 |
| Owner at the machine | stage 2 (first release, installed over Wi-Fi off mains); stage 3 (first update on mains) |
| Touches | no firmware: the module on the machine can already update from the fork's releases (L-145). `scripts/release_fork.sh` (T-34), RELEASES.md and the docs. Option A's firmware design (sections 3.2 to 3.5) is not used |
| Waiting on it | nothing: the T-35 bench it waited for ran on mains by log (L-180), and the owner closed T-35 on 2026-12-09 |

## 1. The question

The owner wants updates and checks done over Wi-Fi, not with cables (SQ-03 section 1). The headless module is still
flashed over its own USB port (COM3); J1 stays connected while the machine is unplugged at the wall (AGENTS.md,
Commands). The firmware's only
over-the-air path is upstream's `GitHubOTA`, which downloads a release of the fork from GitHub, and the fork has no
releases (D-14). SQ-02 (done 2026-12-08, L-171) lets the module update the BlackPill over J1 from controller images it
carries, so a new module image now brings the controller along. It does not cover how the module itself gets a new
image, which is the one cable left for routine updates.

This quest decides how the module should take a new image over Wi-Fi, who may send one, what the machine does while an
update runs, and what happens when an update fails.

## 2. What we know (2026-12-08)

### 2.1 The update path the module has today (upstream's)

- **How it works.** `GitHubOTA::checkForUpdates()` asks for `<GM_OTA_RELEASE_URL>latest` and reads the redirect to
  `.../tag/vX.Y.Z`. On the `nightly` channel it reads `.../download/nightly/version.txt` instead. It parses the version
  and offers an update when that version is greater than the version stamped in the running image. `update()` downloads
  `.../download/vX.Y.Z/<GM_OTA_DISPLAY_FIRMWARE>` into the other app slot, verifies it, makes that slot the boot slot and
  restarts. VERIFIED (code: `lib/OTA/src/GitHubOTA.cpp:40-78`, `:94-139`, `:143-211`).
- **HTTPS only.** `update()` refuses a URL that is not `https://` (`GitHubOTA.cpp:100-105`). TLS trusts only the 19
  root certificates in `lib/OTA/certs/ca_roots.pem` (`GitHubOTA.cpp:33`, `platformio.ini:83-84`). VERIFIED (code). So a
  plain-HTTP server on the LAN cannot feed this path unless the firmware changes. DERIVED.
- **This env's settings.** The update follows the fork, downloads `display-headless-n16r8-firmware.bin` and never offers
  or sends a controller update (`platformio.ini:143-145`, L-145). VERIFIED (code). The fork has no release, so nothing
  is ever offered (RELEASES.md section 1, D-14). VERIFIED (doc).
- **Version stamps.** Untagged builds of the fork are stamped `v0.0.0-g<sha>[-dirty]` (L-166). The version parser reads
  them as 0.0.0 with a suffix, so any numbered release would be offered. Two such builds compare by the letters and
  digits of their hashes, not by commit order (RELEASES.md section 2). So a rolling `nightly` release of untagged builds
  would be offered more or less at random. DERIVED.
- **No authentication.** No code under `src/display` or `lib` calls `setAuthentication`, `authenticate` or anything
  like basic auth (grep, 2026-12-08). The update is started by a WebSocket message (`handleOTAStart`,
  `src/display/plugins/WebUIPlugin.cpp:317-332`). VERIFIED (code). Anyone who can reach the module's web server, on the
  LAN or on its own access point in AP mode, can start an update. They can install only what the fork has published,
  though. DERIVED.
- **Brew and heating.** The periodic *check* is skipped while a process (brew, steam, water, grind) is running
  (`WebUIPlugin.cpp:97-102`). `handleOTAStart` does not look at that, and the update runs inside the main loop
  (`WebUIPlugin.cpp:83-93`). `Controller::onOTAUpdate()`, which would put the machine in standby first, has no caller in
  the tree (`src/display/core/Controller.cpp:1459-1462`, grep). VERIFIED (code). So an update started during a shot
  downloads while the shot goes on, then restarts the module mid-shot. DERIVED.
- **What `ota:update:start` does.** It sets `Controller::updating` (`Controller.cpp:165-166`, `:599-600`). While it is
  set, the web API refuses profile and machine-configuration changes (`WebUIPlugin.cpp:207`, `:354`, `:444`) and the
  system state reads `updating` (`Controller.cpp:781-783`). VERIFIED (code).
- **J1 during a download.** UART receive and the send pump run in their own task
  (`lib/NanoPbComm/src/GaggiMateClient.cpp:47-50`), and the keep-alive ping goes out from the logic task on core 0
  (`Controller.cpp:149`, `:753-766`). Neither waits on the main loop, so the link should stay fed while the main loop
  downloads. DERIVED (code reading). Not observed during an update.
- **The BlackPill's link-loss stop.** With no ping for 20 s the BlackPill switches heater and pump off
  (`lib/GaggiMateController/src/GaggiMateController.h:24`, `GaggiMateController.cpp:447-448`, `:615-617`). VERIFIED
  (code). How long the module takes to restart and bring J1 back is not measured. L-167 saw the link back 4 s after a
  *BlackPill* reset, which is the other direction. BENCH needed.
- **After a restart.** The module starts in standby (`Controller.cpp:62`) and switches to the owner's start-up mode once
  the controller is up (`Controller.cpp:470-473`). So an update can end with the boiler heating again if the start-up
  mode is brew. VERIFIED (code).
- **Watchdog.** During an update `OtaWatchdogRelax` widens the 5 s task watchdog to 60 s, because flash erases stall
  core 0 (`GitHubOTA.cpp:11-18`; upstream saw two field crashes from this). VERIFIED (code). Any new path needs the same.

### 2.2 Flash layout and rollback

- **Two app slots.** The board file (`boards/LilyGo-T-RGB.json`, inherited from `env:display`) uses
  `default_16MB.csv`: `app0` and `app1` of 0x640000 (6,553,600 B) each, plus `otadata`, `spiffs` (LittleFS, 0x360000)
  and `coredump`. VERIFIED (framework file, Arduino-ESP32 package `3.20017.241212`). The module build is 3,415,173 B
  with SQ-02's two controller images inside (L-171), 52 % of a slot. DERIVED.
- **Profiles and shots are safe.** The web UI ships inside the app image, and an update never writes LittleFS
  (`GitHubOTA.cpp:127`, `WebUIPlugin.cpp:254-256`). VERIFIED (code).
- **What is checked before a boot.** `esp_ota_end` checks the image header, checksum and appended SHA-256 before the slot
  can boot (`GitHubOTA.cpp:198-203`). That is an integrity check, not a signature: any valid ESP32-S3 app image passes.
  The module checks no signature, and the fork has no signing key (RELEASES.md section 4). DERIVED.
- **Rollback is built in but switched off in practice.** The framework's ESP32-S3 SDK config sets
  `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE 1` in all six memory variants
  (`framework-arduinoespressif32/tools/sdk/esp32s3/*/include/sdkconfig.h`). VERIFIED (framework). But Arduino's start-up
  marks a new image valid straight away. `initArduino()` calls the weak `verifyOta()` (default `true`) and then
  `esp_ota_mark_app_valid_cancel_rollback()`. It waits only if the weak `verifyRollbackLater()` returns `true`
  (`cores/esp32/esp32-hal-misc.c:203-234`). VERIFIED (framework source). The module overrides neither (grep). VERIFIED.
  So a new image that gets as far as `initArduino()` is kept, even if it then crash-loops or never joins Wi-Fi, and
  recovery means USB. DERIVED.
- **Rollback behaviour in ESP-IDF.** If an image still waiting for verification resets, the bootloader marks it aborted
  and boots the previous slot. UNVERIFIED (ESP-IDF OTA documentation as remembered; re-read it in stage 1). That the
  bootloader PlatformIO flashes was built with the same SDK config is DERIVED (same package), not checked.

### 2.3 Standard pieces already in the toolchain

- **ArduinoOTA and espota.** The `ArduinoOTA` library and `tools/espota.py` (plus `espota.exe`) ship in the framework
  package. VERIFIED (package listing). PlatformIO uses them for `upload_protocol = espota`. UNVERIFIED (PlatformIO docs
  as remembered).
- **The espota protocol.** The PC sends a UDP invitation to port 3232. With a password set, the module answers with a
  nonce and checks an MD5 challenge built from MD5(password) (`libraries/ArduinoOTA/src/ArduinoOTA.cpp:119`,
  `:189-226`). The module then opens a TCP connection *back* to the PC (`ArduinoOTA.cpp:270`; `espota.py:78-79`
  listens). The image's MD5 is checked by `Update.setMD5` (`ArduinoOTA.cpp:260`). VERIFIED (framework source).
  Consequences: Windows Firewall has to let Python (or `espota.exe`) accept one inbound connection, and the image
  crosses the LAN unencrypted. DERIVED.
- **The password stays out of the image.** `setPasswordHash()` takes the MD5 hex, so the plain password is never in the
  image (`ArduinoOTA.cpp:84-87`). VERIFIED (framework source).
- **mDNS.** ArduinoOTA calls `MDNS.begin` unless `setMdnsEnabled(false)` is set (`ArduinoOTA.cpp:107`, `:136-137`). The
  module's `mDNSPlugin` already starts mDNS (`src/display/plugins/mDNSPlugin.cpp:34`). VERIFIED (code). So ArduinoOTA's
  own mDNS should stay off, and `gaggimate.local` keeps working as it does now. DERIVED.
- **Web server authentication.** The module's web server, ESPAsyncWebServer 3.12.0, has per-handler Basic and Digest
  authentication (`AsyncAuthenticationMiddleware`, `setAuthentication`; `ESPAsyncWebServer.h:410`, `:1274`, `:1532` in
  `.pio/libdeps/display-headless-n16r8/`). VERIFIED (library source).
- **Other update servers.** The framework's `HTTPUpdateServer` needs the synchronous `WebServer`, so it would be a second
  web server on a port of its own. VERIFIED (framework source). Third-party ElegantOTA offers an upload page for the
  async server; its licence and fit were not checked. UNVERIFIED.

### 2.4 Rules that shape the design

- The fork is public: no password and no LAN address may go into the repo (AGENTS.md hard rule 4).
- PLAN section 3 rule 4 says "No web UI updates. Flash both boards over USB" until a release has been published and
  tried. A Wi-Fi push needs the owner to amend that rule for this path (Q7).
- Side quests make no web UI changes (README rule 1), so a new upload *page* is out. An API endpoint is allowed.
- The thermal-runaway shutoff, the 20 s link-loss stop, the STM32 fail-safe and the task watchdog run on the BlackPill
  and stay as they are (hard rule 1).

## 3. The idea

### 3.0 Decision (owner, 2026-12-08)

**Option D, the way upstream updates (LEDGER D-17, which replaces D-14).** The fork publishes releases on GitHub, and the
module installs one when the owner presses Update in its web UI or in the Android app. No firmware change is needed: the
module on the machine (`8edc163`) already follows the fork's releases and downloads `display-headless-n16r8-firmware.bin`
(L-145). Since SQ-02 the module image carries the controller's slot builds, so one release updates both boards (T-34 makes
the release script build them in).

| Question | Answer |
|---|---|
| Q1 Option | D, as upstream. |
| Q2 Password | None, as upstream. Only the owner's GitHub account can publish a release. Anyone on the Wi-Fi can press Update, but gets only what was published. |
| Q3 Module's own access point | As upstream: the update needs internet, so it works on the home Wi-Fi and not on the module's own access point. |
| Q4 Standby first | As upstream for now: no idle check and no standby before an update, so an update started during a shot restarts the module in the middle of it. The idle check and standby are proposed as T-55, written so it could go to upstream later. |
| Q5 Rollback | As upstream for now: a new image is kept at once. The rollback after a health check (3.4) is proposed as T-56, also a candidate for upstream. |
| Q6 Gate on the GitHub path | Part of T-55. |
| Q7 PLAN rule 4 | Yes: amended on 2026-12-08. The module may update from a fork release once stage 2 has rehearsed one off mains. |
| Q8 Windows Firewall | Does not apply: the module downloads, and the PC sends nothing. |

**Superseded on 2026-12-08 by LEDGER D-19:** there is no nightly any more. Test builds are the pre-releases
`v<upstream>-g<sha>`, published and installed by agents (RELEASES.md sections 1 and 4, T-60). As decided at the time:

**Test builds go out as pre-releases.** Builds that need testing are published as the rolling `nightly` pre-release, which
only a module set to the nightly channel in its update settings sees (L-174). The owner is fine with these being public,
and with the simulator (SQ-06 Q1) fewer builds need the machine. Stable releases are tagged
`v<upstream X.Y.Z>-gaggifree<N>` (RELEASES.md section 2). Tags and releases are made when the owner asks (hard rule 5).

The rest of section 3 was written before the decision and recommended option A. Sections 3.2 to 3.5 are option A's
design and are not used. T-55 and T-56 reuse the idle check (3.3) and the rollback (3.4). Option A in plain words: the PC
that builds the firmware sends it straight to the module over Wi-Fi with the standard Arduino
tool for this (`espota`). The module accepts it only with the owner's password and only while the machine is idle. It
puts the machine in standby before it writes anything, and it keeps the new image only if the image comes up healthy.
Otherwise the module falls back to the old image by itself.

### 3.1 Options compared

| | A. Push from the PC (ArduinoOTA / espota) | B. Upload endpoint on the module | C. Release URL served on the LAN | D. Fork releases on GitHub |
|---|---|---|---|---|
| How | `pio run -e display-headless-n16r8-wifi -t upload`. This new env extends the module's env with `upload_protocol = espota` and `upload_port = gaggimate.local`. The module runs an ArduinoOTA listener. | `POST /api/firmware` on the existing web server, written through `Update`. Sent with `curl --digest` or a small script, or from PlatformIO with `upload_protocol = custom`. | Point `GitHubOTA` at a server on the PC that mimics GitHub's `latest` redirect and download paths. The web UI's update button pulls from it. | Tag `v<X.Y.Z>-gaggifree<N>`, build, publish with `scripts/release_fork.sh` (RELEASES.md section 4), then press Update in the web UI or the Android app. |
| Who may update | Whoever knows the push password (MD5 challenge). | Whoever knows the password (HTTP Digest). | Anyone on the LAN who can run a server at that address. It needs HTTPS with a certificate the module trusts, or a flag that allows `http://`. | Only whoever can publish releases on the GitHub fork (the owner's account). Anyone on the LAN can press Update, but gets only the published image. |
| Firmware diff | One new file behind `GM_OTA_PUSH`, one `#ifdef` line in `Controller.cpp`, flags. | A new handler and a write task (about 2-3 times A's code) behind a flag. | The release URL has to become a run-time setting (a LAN address must not be in git), plus HTTP or certificate work in `lib/OTA`. This changes upstream files the most. | None. The env already follows the fork (L-145). |
| Builds it can install | Any build, including untagged dev builds and older ones. | Any build. | Numbered builds only (version must climb, 2.1). | Tagged release builds only. |
| Main drawbacks | Windows Firewall must allow the connect-back (2.3). A UDP listener on port 3232 is always on. MD5 challenge: a LAN sniffer could guess a weak password offline. | The upload arrives in AsyncTCP's task on core 0, and flash writes there stall the web server and Wi-Fi (the reason for `OtaWatchdogRelax`). Needs a hand-off queue, so it is more custom code. No browser page (rule). | Most code, a server to keep running, LAN address handling. | Reverses D-14. Every update is tag + build + push + publish (public, about 10 min, internet needed). No dev builds. PLAN rule 4 trial first. |

**Recommendation: A.** It is the standard Arduino and PlatformIO way to update an ESP32 over Wi-Fi. It needs the least
custom code, keeps D-14, fits how the owner already works (build on the PC, then flash), and installs dev builds. It
writes from the main loop over a plain socket, not inside the web server's task. B is the fallback if the owner's PC
cannot allow the connect-back (Q8). D needs no firmware at all and stays possible later if the owner ever wants
releases. Sections 3.3 and 3.4 apply to whichever option is chosen.

### 3.2 Who may push (authentication)

- **A shared password that the owner sets and that never enters git.** Default: the PC environment variable
  `GM_OTA_PUSH_PASSWORD`. A small `extra_scripts` hook in the new env turns it into the MD5 hash for the firmware
  (`setPasswordHash`) and hands the plain password to espota's `--auth`. The alternative is a git-ignored local `.ini`
  (Q2). Whether PlatformIO's `${sysenv.…}` and a missing `extra_configs` file behave as needed is UNVERIFIED; stage 1
  checks it.
- **Fail closed.** A build without the password leaves the listener out and says so in the build log. There is no
  default password.
- **Use a long random password.** The image holds only the MD5 hash, and the image stays on the owner's PC (no
  releases), but a short password could be guessed from the hash or from a captured challenge.
- **Where it listens.** The listener runs on the LAN and, by default, on the module's own access point too, behind the
  same password. AP mode is when the module is easiest to recover (Q3).
- **What a push can do.** It runs any code on the module. The module drives the BlackPill only through the J1 protocol.
  The thermal-runaway shutoff and the link-loss stop run on the BlackPill and do not depend on the module's code (PLAN
  section 3 rule 2). DERIVED. So a bad module image can do no more than the unauthenticated web UI already can. Since
  SQ-02 the module also updates the BlackPill from the images it carries (L-171), so a module push reaches the
  controller too. SQ-02's own checks guard that step: the bootloader, the trial slot and the confirm after 60 s.

### 3.3 Brew and heating

- **Only when idle.** The listener is polled (`ArduinoOTA.handle()`) only while no process runs
  (`!controller->isActive()`), the machine is not autotuning, and no other update runs. While it is not polled, the
  invitation gets no answer and espota reports "No response from device". So a push during a shot fails cleanly on the
  PC. DERIVED (library design).
- **On start.** Switch the machine to standby, which turns off the heater target, as upstream's unused `onOTAUpdate()`
  intended. Then fire `ota:update:start` with component `display`, so the existing `updating` state blocks web API
  changes (2.1). Widen the task watchdog as `OtaWatchdogRelax` does. On error, fire `ota:update:end` and stay in
  standby.
- **After the restart.** The module comes back in standby and then goes to the owner's start-up mode (2.1). If the
  pushed image carries a different controller build, the module then updates the BlackPill once the machine is in
  Standby. With the owner's start-up mode Brew, that waits until the machine next goes to Standby (L-171). If the
  module takes longer than 20 s to come back, the BlackPill's link-loss stop also cuts outputs, which are already off
  in standby.
- **Brew mode with nothing running.** Pushing while the boiler holds temperature in brew mode with no process running
  still forces standby, and the boiler reheats afterwards. Q4 asks whether to allow a push without standby.
- **Upstream's GitHub path.** It has the same gap (no idle check, no standby). The same gate could be added to
  `handleOTAStart` behind the flag (Q6). It does not matter while D-14 stands, because that path never offers anything.

### 3.4 If an update fails

| What goes wrong | What happens | Design |
|---|---|---|
| Transfer cut: Wi-Fi drops, the PC sleeps, espota is stopped | `Update` aborts, the boot slot is unchanged, and the old image keeps running. DERIVED. | Clear `updating` (`ota:update:end`). The machine stays in standby, and the owner turns it back on. |
| Bytes corrupted on the way | espota's MD5 and `esp_ota_end`'s SHA-256 refuse the image, and there is no switch. DERIVED (2.2, 2.3). | Nothing extra. |
| Wrong but valid image: stock `display-headless` (GPIO43/44, L-138), an upstream image, or an image without the push channel | It would pass every check, boot with the wrong pins (J1 and SD dead), and leave USB as the only way back. DERIVED. | Before writing, check the app description at the start of the image (ESP-IDF `esp_app_desc_t`; offset UNVERIFIED) for this env's marker, and refuse a mismatch. A BlackPill `.bin` is not an ESP32 image and is refused anyway. |
| New image boots, then crash-loops, or never joins Wi-Fi or brings up J1 | Today it is kept (2.2). | Under the flag, override `extern "C" bool verifyRollbackLater()` to return `true`. Mark the image valid only after a health check: Wi-Fi up, web server listening and J1 link up (`controller:ready`) within 3 minutes (Q5). If the image resets before then, the bootloader boots the old slot (UNVERIFIED, 2.2). If it runs but fails the check, call `esp_ota_mark_app_invalid_rollback_and_reboot()`. This also covers upstream's GitHub path, since the hook is global. |
| Router down while the new image starts | The health check fails, and a good image is rolled back. | Acceptable: the old image comes back, and the owner pushes again. Q5 can widen the check, for example to the AP or J1 alone. |
| Power cut during the write | The old slot is untouched until `esp_ota_set_boot_partition`, so the module boots the old image. DERIVED (ESP-IDF design, UNVERIFIED). | Nothing extra. |
| Network watchdogs (`NetworkWatchdogPlugin`, `WifiStaWatchdogPlugin`) restart the module while the main loop is busy with the transfer | Not checked. UNVERIFIED. | Stage 1 reads them, and pauses them during a push if needed. |
| Both slots bad | The module is unusable until reflashed. | USB over COM3 stays the fallback, as today. The first image with the flag has to go on over USB anyway. |

### 3.5 The diff against upstream

- **New fork-only file:** `src/display/plugins/PushOtaPlugin.{h,cpp}`, all inside `#ifdef GM_OTA_PUSH`. It holds the
  ArduinoOTA set-up (mDNS off), the idle gate, standby, the watchdog widening, the image marker check, and the
  `verifyRollbackLater()` override with its health check. The gate and health logic go in a header that can be tested
  on the host, like the other `test/test_*` suites.
- **Changed upstream file:** `src/display/core/Controller.cpp`, one `#ifdef GM_OTA_PUSH` `registerPlugin` line, in the
  same way `GM_REMOTE_LOG` is wired in (`Controller.cpp:12`, `:285`). Optionally `WebUIPlugin.cpp` for the GitHub-path
  gate (Q6).
- **`platformio.ini`:** `-DGM_OTA_PUSH` plus `ArduinoOTA` and `Update` (framework libraries, no new download) in
  `env:display-headless-n16r8` only. A new `env:display-headless-n16r8-wifi` extends it and changes upload settings
  only, so both envs build the same image. Plus the password hook script.
- **Stock envs** (`controller`, `display`, `display-headless-8m`) are unchanged, and stage 1 builds them to show it.
  Flash cost of ArduinoOTA and `Update`: not measured. UNVERIFIED.
- **Option D** would change no file. **Option B** would change about the same files as A, with more code in the new one.

## 4. Stages

### Stage 0: Design

- **Needs:** nothing at the machine.
- **Do:** this file.
- **Done (2026-12-08):** the owner chose option D and answered Q1 to Q8 (3.0).

### Stage 1: Release tooling (T-34)

- **Needs:** stage 0. Nothing at the machine.
- **Do:** T-34 in TASKS.md. In short: `scripts/release_fork.sh --build` builds the controller's slot images into the module
  and checks them; a nightly mode publishes or replaces the `nightly` pre-release with a `version.txt`, as upstream's
  `build-nightly.yml` does (L-174); test on the host how the module orders builds made after a tag; find out what a pushed
  `v*` tag starts in the fork's Actions; bring RELEASES.md up to date for D-17.
- **Done when:** T-34's **Done when** holds.
- **Done (2026-12-08, T-34, L-174, L-177):** dry runs only; nothing was tagged, pushed or published. The release and the
  nightly mode passed on a throwaway clone with a local tag, and a module built without the controller images is refused.
  Two things for stage 2: there is no nightly before the first release (an untagged stamp does not order by age, L-174),
  and a test build such as T-35's crash loop needs its flag in a commit (`platformio.ini`), because
  `scripts/build_controller_images.sh` and `scripts/release_fork.sh --build` refuse `PLATFORMIO_BUILD_FLAGS`.

### Stage 2: First release, installed over Wi-Fi off mains

- **Needs:** stage 1. The owner asks for the tag and the release (hard rule 5). The machine is unplugged at the wall. The
  module's USB-C goes to the PC for power and as the fallback, J1 stays connected, and the ST-Link goes on the PC if the
  T-35 bench runs in the same sitting (it reads the outputs over SWD).
- **J1 stays connected.** R-17 asked for the first web UI update to run with J1 unplugged, because the stock update
  could send a controller image over it. Since T-02 the module never offers a controller update (L-145, VERIFIED code), and a
  stock controller image cannot install on the STM32 anyway (R-17, L-138). Unplugging the four loose wires would add the
  risk of plugging them back wrong and protect nothing. DERIVED (agent's call, 2026-12-08).
- **Do:**
  - Publish the first release (as a draft first, then publish it after a look).
  - Start `scripts/bench/remote_log.py` in the background.
  - Press Update in the web UI (channel `latest`). Check the new stamp in `/api/status`. From the log, find how long the
    module took to come back and whether the BlackPill's 20 s link-loss stop fired. Then the module updates the
    controller over J1 before it applies the startup mode (SQ-02, T-35).
  - In the same sitting, if the owner wants: the T-35 bench. Its crash-loop module goes out as a test build (D-19):
    publish it, install it with `gm.py update <tag>`, and go back the same way with the release's tag.
- **Done when:** a release has installed over Wi-Fi, and a LEDGER entry records the stamp, the restart time and the link
  drop.

- **Result (2026-12-08, L-179; BENCH, the length of the web UI outage DERIVED):** `v1.10.0-gaggifree1` was published and installed on the module over Wi-Fi. The download
  took 26 s, and the web UI was gone for about 10 s while the module restarted. The owner left the ST-Link off. Without
  it, the BlackPill did not run (the J1 link came up and dropped within a second, again and again), so the module sent it
  nothing, and the link drop during a module restart could not be measured. The owner moved the BlackPill's update to the
  next power-on on mains (stage 3).

### Stage 3: Daily use

- **Needs:** stage 2. PLAN section 3 rule 4 is already amended (Q7, 2026-12-08).
- **Owner at the machine:** unplug the module's USB-C from the PC, then plug the machine in at the wall as for daily use.
  Nothing else to connect.
- **First, the BlackPill's update (left over from stage 2).** Before the owner plugs in, start
  `python -u scripts/bench/remote_log.py "$TEMP/sq05-stage3.log"` in the background. At this start the module should send
  the release's slot build to the BlackPill over J1 (`8edc163` to `v1.10.0-gaggifree1`), keep the machine in Standby until
  the new build answers (T-35), then apply the startup mode (Brew). The new build is confirmed after 60 s. Record the times,
  the controller's version in the web UI, and whether the 20 s link-loss stop fired.
- **Result of that first step (2026-12-08 evening, L-180; BENCH):** done. Brew waited, the slot A build went over in 10 s, the J1
  link was down 7.5 s, Brew came 26.5 s after the module's start, and the controller confirmed after 63 s. Both boards run
  `v1.10.0-gaggifree1`. The link-loss stop did not fire. The module then restarted three times in its first minute (T-57).
- **Do:** the first update on mains, with the machine idle and the module's USB-C unplugged. Then make "release and Update
  over Wi-Fi, USB as the fallback" the module's flashing step in AGENTS.md, HANDOVER.md, RELEASES.md and the bench README.
- **Done when:** one update on mains has gone through, and the docs say so.

## 5. Risks and limits

With option D (3.0):

- **Safety code is untouched.** No firmware changes. The BlackPill's thermal-runaway shutoff and 20 s link-loss stop still
  apply while the module restarts.
- **An update during a shot** restarts the module in the middle of the shot, as on upstream. Don't press Update during a
  shot. T-55 (done 2026-12-09, L-195) refuses it and puts the machine in Standby before any other update, once the module
  runs a build with it; until then the module on the machine does not have it.
- **No rollback.** A release that boots but then crash-loops or never joins Wi-Fi stays installed, and recovery means USB
  (COM3), as on upstream. T-56 would roll it back by itself.
- **Public builds.** Every release and pre-release is public, test builds included (the owner's choice).
- **Releases cost time.** Each one is a tag, a build and a publish, about 10 minutes, and needs internet.
- **Two boards per release.** Since SQ-02 a module release also updates the BlackPill, guarded by SQ-02's own checks.

Option A's risks, kept for reference:

- **Safety code is untouched.** Nothing on the BlackPill changes. The push stops heating (standby) before it writes, and
  the BlackPill's own stops still apply.
- **Stuck until USB.** A wrong-but-valid image that passes the marker check and lacks the push channel still needs USB.
  The marker check and the late rollback make this unlikely, not impossible.
- **LAN exposure.** One shared password, an MD5 challenge, and an unencrypted transfer. Anyone with the password can
  install anything on the module. Today anyone on the Wi-Fi can already run the machine from the web UI (SQ-03 Q1).
- **A busy main loop.** For the length of the transfer (not measured; roughly tens of seconds for 3 MB), the web UI
  stops responding. J1 should stay fed (2.1), and stage 2 checks this.
- **Growing reach.** Since SQ-02, updating the module also updates the BlackPill, so the push password guards both
  boards.
- **The PLAN rule conflict.** Until Q7 is answered, the rule "flash both boards over USB" stands.

## 6. Open questions

All answered by the owner on 2026-12-08. The answers are in 3.0.

1. Q1: Which option: A (recommended), B, or D (which reverses D-14)? C is not recommended. **D.**
2. Q2: Where does the push password live? **No password, as upstream.**
3. Q3: Listen on the module's own access point too? **As upstream: home Wi-Fi only.**
4. Q4: Always switch to standby before an update? **As upstream for now. Proposed as T-55.** Done in T-55 (2026-12-09,
   L-195), not on the machine yet.
5. Q5: What does a new image have to show to be kept? **As upstream for now (kept at once). Proposed as T-56.**
6. Q6: The idle gate and standby on upstream's GitHub update path? **Part of T-55.** Done (2026-12-09, L-195).
7. Q7: Amend PLAN section 3 rule 4? **Yes, amended on 2026-12-08.**
8. Q8: Windows Firewall for espota? **Does not apply to option D.**

## 7. Log

- 2026-12-08: written (stage 0, design only), on request from another session. The facts were read from the code and
  from the installed framework (Arduino-ESP32 package `3.20017.241212`). Nothing was built or run.
- 2026-12-08: shelved by the owner the same day (SHELVED.md section 4, branch `shelved/module-wifi-update`), then
  un-shelved at the owner's request and landed on `master`. Updated for SQ-02 being done (L-171). Still stage 0; Q1 to
  Q8 are unanswered.
- 2026-12-08: stage 0 done. The owner chose option D, upstream's own update path, with every answer "as upstream" except
  Q7 (yes). Test builds may go out publicly as pre-releases. Recorded as LEDGER D-17, which replaces D-14. The pre-release
  route through the nightly channel was read from the code (L-174). T-34 becomes stage 1. The idle check and standby
  (Q4, Q6) became T-55 and the rollback (Q5) T-56, both proposed. PLAN section 3 rule 4 was amended.
- 2026-12-08: stage 1 done (T-34, L-177). `scripts/release_fork.sh` builds the controller's slot builds into the module and
  checks them, publishes the bootloader and slot A for the ST-Link, and has a nightly mode; the module's ordering of the
  stamps is host-tested (L-174); upstream's publishing workflows are disabled on the fork. Next: stage 2.
- 2026-12-08 evening: stage 2 done for the module (L-179). The owner asked for the tag and the release; `v1.10.0-gaggifree1`
  (`ca76738`) was published, and the module installed it over Wi-Fi off mains. The BlackPill had no power without the
  ST-Link, so its update moved to the first power-on on mains (stage 3), the owner's choice. Next: stage 3.
- 2026-12-08 evening: stage 3's first step done on mains (L-180): the module updated the BlackPill before Brew. Then the
  module restarted three times in its first minute and stayed up after that; the cause is unknown (T-57). Still open in
  stage 3: the first update of the module itself on mains, which needs the next release, and the docs.
- 2026-12-09: T-55 done (L-195), host-tested and sim-tested, not on the machine. Behind `GM_OTA_START_GATE`, the web UI's
  Update is refused while a process or an autotune runs and otherwise puts the machine in Standby before the download.
  The web app does not show the refusal yet (T-73).
