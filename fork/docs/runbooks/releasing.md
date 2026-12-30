# Releasing and installing the fork's firmware

How a commit of the fork becomes firmware on the machine: how the module finds updates, the tag scheme, publishing a test
build or a release with `fork/scripts/release/release_fork.sh`, the checks before a release, and installing a build with
`fork/scripts/bench/gm.py update`. It is for the owner and for agents. How the BlackPill's bootloader and slots work is in
[firmware-update.md](../architecture/firmware-update.md); going back to Gaggiuino is in [rollback.md](rollback.md).

## 1. In brief

The fork publishes its firmware as GitHub releases on its own repository, `pvyleta/gaggimate`, never on upstream's. There
are two kinds:

| | Release | Test build |
|---|---|---|
| Tag | `v<X.Y.Z>-mateuino<N>`, for example `v1.10.0-mateuino2` | `v<X.Y.Z>-g<sha7>`, for example `v1.10.0-g1a2b3c4` |
| On GitHub | a release marked "latest" | a pre-release, never "latest" |
| Who publishes it | the owner, or an agent the owner told to | an agent, without asking, when a test needs it |
| How the module gets it | Update in the web UI or the app, or by its tag | only by its tag |
| Steps | section 6 | section 5 |

Each one carries the module's image, and the module's image carries the BlackPill's controller, so installing it on the
module updates both boards (section 2.4). An install goes over Wi-Fi, with `gm.py update <tag>` or the web UI
(section 7). Whether an agent may install a build without the owner's yes is read from the diff by
`fork/scripts/dev/install_needs_owner.py` (section 7.1; AGENTS.md hard rule 5,
[ADR 23](../adr/0023-what-an-agent-may-install-without.md)).

Everything published is public, and nothing deletes old test builds, which accumulate as pre-releases
([ADR 17](../adr/0017-the-module-updates-over-wi-fi.md), [ADR 19](../adr/0019-no-nightly-agents-publish-and-install.md)).
`gh release list -R pvyleta/gaggimate` lists them; which one the machine runs is in
[the docs' README](../README.md#where-things-stand). The first four releases were named `-gaggifree<N>`; that name is
retired and they were removed on 2026-12-12 ([ADR 40](../adr/0040-releases-are-named-mateuino.md)).

## 2. How the module finds updates

### 2.1 The module's update flags

`env:display-headless-n16r8` (`fork/platformio.ini`) changes upstream's update path with build flags, read in
`src/display/plugins/WebUIPlugin.h` and `lib/OTA/src/GitHubOTA.h`. Without them the values are upstream's, so the stock
envs are unchanged.

| Flag | In `display-headless-n16r8` | In the stock envs |
|---|---|---|
| `GM_OTA_RELEASE_URL` | `https://github.com/pvyleta/gaggimate/releases/` | `https://github.com/jniebuhr/gaggimate/releases/` |
| `GM_OTA_DISPLAY_FIRMWARE` | `display-headless-n16r8-firmware.bin` | `display-headless-firmware.bin` (`display-firmware.bin` without `GAGGIMATE_HEADLESS`) |
| `GM_OTA_NO_CONTROLLER_UPDATE` | set: upstream's controller update, an ESP32 image sent over the link, is never offered, reported or attempted | not set |
| `GM_OTA_INSTALL_TAG` | set: installs a build named by its tag (section 2.3) | not set |
| `GM_OTA_START_GATE` | set: Update waits for an idle machine and goes to Standby first (section 2.2) | not set |
| `GM_OTA_CHECK_RETRY` | set: the first release check runs 5 s after Wi-Fi connects, and a failed one is retried sooner (section 2.2) | not set |
| `GM_CONTROLLER_SLOTS` | set: the module carries the controller and updates it (section 2.4) | not set |
| `GM_MODULE_ROLLBACK` | set: a new module image runs on trial and is kept only once healthy (section 2.5) | not set |

`env:display-wide-191` sets the same flags, with `display-wide-191-firmware.bin` as its asset.

The module downloads an asset of its own name because a stock headless image has other pins and would cut the J1 link
(R-17, [gaggimate.md](../architecture/gaggimate.md) section 5). `GM_OTA_DISPLAY_FILESYSTEM` can be overridden too, but
nothing downloads that asset: the web UI is inside the app image, and an update leaves LittleFS, with the profiles and
shots, alone.

### 2.2 The latest release

The module's own update uses upstream's `latest` channel (`lib/OTA/src/GitHubOTA.cpp`, `common.cpp`):

1. It requests `<GM_OTA_RELEASE_URL>latest`, reads the redirect to `.../tag/<tag>` and parses the tag after its `v` as a
   version. GitHub's `releases/latest` is the newest release that is neither a draft nor a pre-release, so the check never
   sees a test build.
2. It offers that release when its version is above the version stamped in the running image (section 9.2). A module
   that runs a test build is always offered the latest release, as the way back (`gm_ota::offered()` in
   `fork/lib/gm_update/src/OtaTag.h`), whatever the release's word since ADR 42. The exception is a test build from
   before ADR 40 (made when releases were named `-gaggifree`), or from before ADR 42 with a release of another word than
   `mateuino`: it is not offered that release and refuses it by tag, so install a newer test build by tag first, then the
   release.
3. Update downloads `.../download/<tag>/<GM_OTA_DISPLAY_FIRMWARE>` over HTTPS into the other app partition and restarts.

The module's check runs 5 s after Wi-Fi connects, every 30 minutes after that, and at once when a client sets the
update channel (`req:ota-settings` with a `channel`). Until a check has found a release, a failed one is tried again
after 30 s, then after twice as long each time, up to the 30 minutes; a Wi-Fi reconnect starts that over. The module
keeps the last release it found, so a failed check after that waits the 30 minutes (`GM_OTA_CHECK_RETRY`,
`fork/lib/gm_update/src/UpdateCheckSchedule.h`, #294). Upstream's first check waits the full 30 minutes from the start,
and so does a failed one. The check is skipped while a process runs. Upstream's
`nightly` channel is still in the web UI's update settings; it looks for a release tagged `nightly` and its `version.txt`.
The fork publishes none, so a module on that channel is offered nothing (DERIVED, from the code and the fork's releases).

Update in the web UI and in the Android app, and `gm.py update --latest`, all send `req:ota-start` without a tag. With
`GM_OTA_START_GATE` the module refuses it while a shot, flush, steam, hot water or grind runs, while the PID autotune
runs, while another update is under way, or when its last check offered nothing. A refusal is the event `evt:ota-refused`
with the request's `rid` and the reason, and leaves the machine as it was; the web UI's System page sends a `rid` and
shows the refusal of its own request with its reason (`updateRefusal()` in `web/src/utils/updateBlock.js`, #315).
Otherwise the module first puts the machine in Standby, so the heater's target drops, and then downloads. The decision
is `src/display/core/OtaStartGate.h`, tested by `test/fork/test_ota_start_gate`.

### 2.3 A build by its tag

With `GM_OTA_INSTALL_TAG`, `req:ota-start` with a `"tag"` installs `.../download/<tag>/<GM_OTA_DISPLAY_FIRMWARE>` of that
release, whatever its version: test builds, and older releases too. `gm.py update <tag>` sends it (section 7.2).

- The tag may have any name, like upstream's releases ([ADR 42](../adr/0042-the-module-installs-any-url-safe-tag.md)):
  `gm_ota::isInstallableTag()` asks only that it stays one path segment of the download URL, at most 32 letters, digits,
  `.`, `_` and `-`, starting with a letter or a digit. A slash, `?`, `#`, `%`, a space or a `..` segment never passes. A
  tag no release has fails as a download.
- The module takes it only in Standby with no process, autotune or other update running, and looks again on its main task
  right before it writes the image.
- A refusal is `evt:ota-refused` with the tag, the request's `rid` and the reason. A failed download is phase 5 in
  `evt:ota-progress`, and the module keeps the build it had.
- `res:ota-settings` says `installTag: true`. Images up to the fork's first release lack install by tag; such a module takes
  only the latest release (section 7.3) or USB.

There is no password: anyone on the Wi-Fi can send the request, and gets only what the fork has published, older releases
and test builds included.

### 2.4 The BlackPill comes with the module

`display-headless-n16r8` embeds the controller's two slot builds of its own commit
([firmware-update.md](../architecture/firmware-update.md) section 11.3). At each start, the module asks the controller
which build runs and sends the build for the free slot over J1, or switches back with no transfer when the other slot
already holds it. The new build runs on trial and confirms itself after 60 s of healthy running with the module; one that
crashes or never confirms is reverted and not sent again. The module keeps the machine in Standby until that check has
decided (at most 60 s, unless an install has begun) and only then applies the startup mode (the owner's is Brew), so the
update goes ahead at once (firmware-update.md section 8). Upstream's own controller download stays off
(`GM_OTA_NO_CONTROLLER_UPDATE`).

So a controller update is a module update, and every release and test build carries both. What was seen on the machine
is in section 9.4.

### 2.5 Limits of the update path

- **It needs the internet:** the home Wi-Fi, not the module's own access point.
- **The module's own rollback covers only the first minute.** A new module image runs on trial: it is kept once it is
  on the home Wi-Fi with its web server up after 60 s, and the previous image comes back if it is not by 180 s or if the
  module restarts before it is kept, a power-off included
  ([ADR 39](../adr/0039-a-new-module-image-is-kept-only-once-healthy.md); BENCH off mains on 2026-12-11 with test
  builds, [#148](https://github.com/pvyleta/gaggimate/issues/148): a healthy build kept, and a build restarted during
  its trial or never healthy rolled back). An image that fails later, or both images bad, still needs
  USB (section 7.5). Meanwhile another update is refused (`esp_ota_begin` fails with `ESP_ERR_OTA_ROLLBACK_INVALID_STATE`)
  and shows as failed: wait a minute after an update before the next one. The module's log at
  `/api/controller/log` (`gm.py log`) says `module image: ... kept` or why it went back. Releases made before it keep a
  new image at once. The controller has its own trial and revert (section 2.4).
- **The machine's buttons still work during a download**, as on upstream, so a wake from Standby is possible then.
- **The Standby before the download is not visible.** An offered update started from Brew in the web UI installed on
  2026-12-11, but clients kept showing Brew until the restart
  ([#275](https://github.com/pvyleta/gaggimate/issues/275), [lab notebook](../lab-notebook/2026-12-11.md)). The gate's
  refusals were seen (L-T92-1).
- Only the fork's releases are read, so versions need to be ordered within the fork only. The hazard of a bad image is
  H-11 in the [hazard log](../safety/hazard-log.md#h-11-a-bad-firmware-image-on-a-board).

## 3. Tags and version stamps

### 3.1 The tag scheme

- **A release** is `v<X.Y.Z>-mateuino<N>`, and the release has the same name. `X.Y.Z` is the newest upstream release in
  the upstream commit that `master` last merged: `v1.10.0` (2026-11-18) on 2026-12-10, since the merge of upstream's
  `27fe64d` ([upstream-merge.md](upstream-merge.md) section 7). `N` is the fork's build number on that base: one more for
  every release, and 1 again after a merge brings a new upstream release (`v1.11.0-mateuino1`). Nothing goes between
  `mateuino` and `N`, and the word is lower case ('M' sorts before 'g' and the release would read older than a test
  build). A release is marked "latest" in GitHub, never "pre-release" or "draft", because `releases/latest`
  skips those, whatever the tag looks like. When to release, and its tag, is the owner's decision.
- **A test build** is `v<X.Y.Z>-g<sha7>`: upstream's number and the first seven hex digits of the commit, with no build
  number (ADR 19). `release_fork.sh --test` makes the name, taking the highest `X.Y.Z` among the `v*` tags merged into
  HEAD. It is a pre-release, never "latest".

`release_fork.sh` takes a release tag only if it matches `^v[0-9]+\.[0-9]+\.[0-9]+-mateuino[1-9][0-9]*$`.
Which part is whose:

- **The fork's:** the two shapes above, enforced only by `release_fork.sh`; install by tag (`gm.py`'s `RELEASE_TAG`, the
  module's `isInstallableTag()`) takes any URL-safe name (ADR 42); and a module on a test build is always offered the
  latest release, whatever its word, as the way back (`gm_ota::offered()`).
- **Upstream's:** every other Update offer, which is upstream's semver comparison (section 9.2). It compares the words
  as text, so a new release word must sort after the word it replaces, in lower case, or modules on the old releases are
  not offered it; and after the `g` of test builds, which a module on a test build from before ADR 42 needs. It also reads only up to the third dot, so a build number is glued to the
  word (section 9.1). The word must not contain `tag` (as `stage` or `vintage` do): the update check replaces every `tag`
  in the release's address with `download` (`lib/OTA/src/common.cpp`), and would look for a release that does not exist.

Why the tags look like this is in section 9.1.

### 3.2 What a build is stamped with

`scripts/auto_firmware_version.py` writes the version into `src/version.h` (`BUILD_GIT_VERSION`) at every build:

1. If `GM_BUILD_VERSION` is set, that string. `release_fork.sh --test` sets it to the test build's tag, because that tag
   is not made locally; `fork/scripts/ci/compare_images.sh` pins it too.
2. Otherwise `git describe --tags --dirty --match "v*"`, leaving out the test builds' tags: a hash does not order by age,
   so no other build may take a test build's name. At a release tag that is the tag itself; three commits later
   `v1.10.0-mateuino2-3-g<sha>`; with uncommitted changes, `-dirty` at the end.
3. If that prints nothing and the env sets `custom_version_fallback = commit` (`display-headless-n16r8`,
   `controller-stm32-blackpill` and its slot envs), `v0.0.0-g<sha7>`, with `-dirty` when the tree is dirty: 15
   characters, or 21. The stock envs then stamp an empty version.

Why `v0.0.0-g<sha>` and not a bare hash: at every boot the module parses its own version and the controller's with
`from_string(version.substring(1))` (`lib/OTA/src/semver_extensions.cpp`), which needs two dots. A bare hash throws
`std::out_of_range` (VERIFIED, compiled on the host), and on the module the uncaught throw would restart it at every boot
(DERIVED).

This clone is shallow, and `fork/scripts/dev/sync_master.sh` fetches with `--no-tags`, so a build in it finds no `v*` tag
unless one is fetched. The fork on GitHub holds its own release and test-build tags and upstream's tags (`v1.10.0` and
older, and an old `nightly` at `459b16f`), copied when it was forked. In a full clone `git describe` takes the nearest
tag, so a fork tag on or before the built commit wins over upstream's.

A release image must be built from the tagged, clean commit, so that `git describe` prints exactly the tag. An image built
without tags, such as a CI build from a shallow checkout, carries another stamp and would be offered the same release
again after every update. `release_fork.sh` refuses such an image (section 8.2).

**Length.** The controller's version crosses J1 in `SystemInfo.version`, 24 bytes (`max_size:24` in
`lib/NanoPbComm/proto/gaggimate.options`, copied with `strlcpy`), so the module sees at most 23 characters of it. A test
build's stamp is 16 characters and a release's 17 or so, so both cross whole. A build after a tag is longer and is cut:
`v1.10.0-mateuino1-7-g86e934a` arrives as `v1.10.0-mateuino1-7-g86`. Every 23-character cut of the scheme still parses
(`test/fork/test_ota_version_order`), so the module does not restart over it. The web UI's System page shows the cut, and
`gm.py` compares only the first 23 characters of the controller's version. The update at start decides by the slots' MD5
sums (`planUpdate()`), and `INFO` carries each slot's full version, in 64 bytes, for the module's log.

## 4. Before publishing

- Work in Git Bash. The script finds PlatformIO as `pio`, `platformio` or `python -m platformio`, and sets `PYTHONUTF8=1`
  itself. In a new checkout or worktree, run `python fork/scripts/dev/prepare_checkout.py` once before the first build.
- Sign in to GitHub with `gh auth login`. A real run fails without it; a dry run only warns.
- Unset `PLATFORMIO_BUILD_FLAGS` and `GM_BUILD_VERSION`. `--build` refuses to start while either is set, so that no
  test-fault build ([faults-and-watchdog.md](../architecture/faults-and-watchdog.md) section 9.3) and no pinned version
  rides along into a published image.
- Run no other PlatformIO build in the same tree meanwhile. The first STM32 build in a tree downloads a toolchain and
  takes about 15 minutes.
- Have a `v*` tag in the history. A test build is named after the tags merged into HEAD, and the script stops when there
  is none. Fetch the newest release's tag, `git fetch origin tag v1.10.0-mateuino<N>`, and if its commit is still not
  part of the history, deepen it: `git fetch --deepen=200 origin master`. `git tag --merged HEAD --list 'v*'` shows what
  HEAD has.

## 5. Publishing a test build

For a change that has to be tried on the machine. An agent publishes one without asking (AGENTS.md hard rule 5);
installing it is section 7.

1. Commit the change. The commit need not be on `master`, since the tag push takes it to the fork, but the tree must be
   clean, with no untracked files that are not ignored.
2. Run, from the repository's root:

   ```bash
   fork/scripts/release/release_fork.sh --test --build
   ```

   It names the build (section 3.1), builds the web UI (`scripts/build_webui.sh`), the controller's slot builds
   (`fork/scripts/build/build_controller_images.sh`), the bootloader, the module and the wide display, all stamped with
   that name, and checks them as for a release (section 8.2). Then it pushes the tag (`git push origin <sha>:refs/tags/<tag>`) and
   publishes the pre-release (`gh release create <tag> --verify-tag --prerelease --latest=false`) with the assets of
   section 8.1. It asks nothing, and prints the install command at the end.
   - `--display display-wide-191` (or `display-headless-n16r8`) builds and publishes only the board that is on J1, which
     saves the other's build. The other board cannot install that test build, and the site's flash page leaves out one
     without the module's image.
   - `--dry-run` runs every check, stages the files and prints the push and the `gh` command; it pushes and publishes
     nothing. `--skip-web` reuses the web UI already in `src/display/webassets/`.
   - Run again for a commit that is already published, it says so and stops, after its checks (and its build, with
     `--build`). A release of that tag that is a draft, or lacks a display board's image, is a failure: delete it in
     GitHub and run again.
3. Check whether the owner must agree (section 7.1), then install it: `python fork/scripts/bench/gm.py update <tag>`
   (section 7.2).
4. Say that you installed it, and what both boards run now (AGENTS.md hard rule 5).

## 6. Publishing a release

Only when the owner asks (AGENTS.md hard rule 5). The owner runs it, or an agent the owner told to publish this release.

1. **The commit.** A commit on `master`, merged through its pull request with its checks green. Check it out with a clean
   tree.
2. **The BlackPill sim's whole suite.** Pull requests leave out the sim tests tagged slow
   ([sim-stm32 README](../../sim-stm32/README.md)); run all of them on `master` before a release:

   ```bash
   gh workflow run fork-sim-nightly.yml -R pvyleta/gaggimate
   gh run list -R pvyleta/gaggimate --workflow fork-sim-nightly.yml --limit 1    # the run's ID
   gh run watch <run id> -R pvyleta/gaggimate --exit-status
   ```

   It takes about 15 minutes and must pass. Started by hand it always runs, where the nightly schedule skips a commit that
   changed nothing the sim is made from. It runs on `master`'s head, so release that commit.
3. **The tag.** `gh release list -R pvyleta/gaggimate` shows the last release; `N` is one more, or 1 on a new upstream
   base (section 3.1). Create it, annotated, on HEAD:

   ```bash
   git tag -a v1.10.0-mateuino3 -m "v1.10.0-mateuino3"
   ```

4. **Build and check, publishing nothing:**

   ```bash
   fork/scripts/release/release_fork.sh --dry-run --build v1.10.0-mateuino3
   ```

   It builds the web UI, the controller's slot builds, the bootloader, the module and the wide display from that commit,
   runs the checks of section 8.2, stages the assets in `out/fork-release/<tag>/` (git-ignored), and prints the tag push as `TODO` and the
   `gh release create` command a real run would execute. Every check must say `ok`; a `FAIL` stops it. From here until
   step 6, leave the tree and `.pio/build` as they are.
5. **Push the tag**, which makes it and its commit public: `git push origin v1.10.0-mateuino3`. On the fork this starts
   only checks that publish nothing (section 8.3). The script never pushes a release's tag; it passes `--verify-tag` to
   `gh`, so the release uses the tag already on the fork and cannot create one from another commit.
6. **Publish:**

   ```bash
   fork/scripts/release/release_fork.sh v1.10.0-mateuino3
   ```

   Without `--build` it checks and stages the images step 4 built, and warns that nothing shows the bootloader is this
   commit's build (it carries no version stamp); that warning is expected here. It shows the `gh` command and asks you to
   type the tag; without a terminal it refuses. `--yes` skips the question, for an agent the owner told to publish. It
   refuses to overwrite an existing release of that tag, reads the tag on the fork again right before publishing and
   stops if it moved meanwhile. The release is marked "latest", which is what `releases/latest` finds. With `--draft` it
   is created unpublished instead: the module does not see a draft, so publish it in GitHub after a look, marked as the
   latest release.
7. **Install it** (section 7).

## 7. Installing on the machine

### 7.1 Whether the owner must agree

An agent may install a test build or a release on its own only when the build leaves alone what switches the heater, the
pump or the valve (AGENTS.md hard rule 5, [ADR 23](../adr/0023-what-an-agent-may-install-without.md)). That is read from
the diff, not judged:

1. `python fork/scripts/bench/gm.py update` shows what both boards run (`module`, `controller`), whether the module
   installs by tag, the latest release its last check found and whether it offers it. It changes nothing.
2. `python fork/scripts/dev/install_needs_owner.py <module> <controller> <new tag>`, with the `module` and `controller`
   values of step 1 copied as they are, compares each running tag with the new one over the paths listed in the script:
   - the controller's libraries and sources, `fork/stm32`, `fork/lib/gm_hooks` and `lib/overrides`;
   - the J1 link: `lib/NanoPbComm` and `fork/lib/gm_j1`;
   - the build scripts and both `platformio.ini` files;
   - the module's process and controller code, its switch handling (`ButtonHandler`, `SwitchResync.h`), and the plugins
     `BoilerFillPlugin.cpp` and `AutoWakeupPlugin`;
   - all of `fork/display`, `fork/wide` and `fork/ui-wide`;
   - the touch UI's `DefaultUI` and `eez/actions.cpp` in `src/display/ui/default`.

   The two values differ when the BlackPill kept or went back to another build (a rejected trial, a controller flashed
   over the ST-Link); the files of both diffs count. Exit 0: the owner's yes is not needed. Exit 1: it is, and the script
   lists the files that decide it. Exit 2: it cannot tell, for example because a tag cannot be fetched or a running build
   is not a tag (an untagged USB or ST-Link build); ask the owner.
3. A build that changes a safety path (AGENTS.md hard rule 1) also needs the set-up of
   [mains-test-rules.md](../safety/mains-test-rules.md) before it is installed.

### 7.2 By tag: `gm.py update <tag>`

`python fork/scripts/bench/gm.py update <tag>` installs a release or a test build over Wi-Fi; the machine may be on mains
([mains-test-rules.md](../safety/mains-test-rules.md) rule 4). Nothing needs connecting. It:

- refuses a tag the download URL cannot take, and a module that cannot install by tag (section 2.3);
- reports `"changed": false` and does nothing when both boards already run the tag (only for a tag that reads as a
  version, `v<X.Y.Z>` with or without a suffix);
- refuses while a process runs or the machine is starting, updating or autotuning, and otherwise puts it in Standby;
- sends `req:ota-start` with the tag and follows the download. A refusal by the module or a failed download ends it, and
  the mode is restored as below;
- waits through the module's restart until both boards report the tag (for another name, such as `nightly`, until both
  report the same new version), then holds Standby for 75 s (`--settle`), past the
  new controller's 60 s trial, and checks both versions again;
- restores Brew if the machine was in Brew, Steam, Water or Grind before. If someone changed the mode meanwhile, it leaves
  the machine as it is and says why.

`--wait` (600 s) bounds the whole update and `--start-timeout` (30 s) the start of the download. Exit status 0 means
done, 1 refused or not met, 2 the module was not reachable. How it holds and restores the mode, and its one known gap, are
in [fork/scripts/bench/README.md](../../scripts/bench/README.md). Afterwards, say what both boards run.

### 7.3 The latest release: the web UI, the app or `gm.py update --latest`

Update in the web UI or the Android app installs the latest release when the module offers it (section 2.2).
`python fork/scripts/bench/gm.py update --latest` does the same from the PC: it sets the module's update channel to
`latest`, which also makes the module check at once, puts the machine in Standby, presses Update and follows the install
as in section 7.2. It refuses when the module offers nothing within `--check-timeout` (30 s).

### 7.4 Going back

- To the latest release: `gm.py update v1.10.0-mateuino<N>`, or Update in the web UI, which a module running a test
  build is always offered (not a test build from before ADR 40: section 2.2).
- To an older release or test build: `gm.py update <tag>`. The module's own Update never offers an older version.
- The controller follows the module (section 2.4). When the BlackPill's other slot still holds the build the module now
  carries, the module switches back to it with no transfer.
- A module image that does not start or does not join Wi-Fi: USB (section 7.5).
- Back to Gaggiuino: [rollback.md](rollback.md).

### 7.5 Over USB, the fallback

Flashing over a cable happens only when the owner asks, with the machine unplugged at the wall.

1. Build from one commit: `bash scripts/build_webui.sh`, then `bash fork/scripts/build/build_controller_images.sh`, then
   `python -m platformio run -e display-headless-n16r8`. The module's build stops if the controller images carry another
   version stamp. `fork/scripts/release/release_fork.sh --dry-run --build --ignore-tag-state v1.10.0-mateuino<N>` does
   the same build and checks the result; with `--ignore-tag-state` any tag of the release scheme will do, since the tag
   and stamp checks are then warnings.
2. Unplug the machine at the wall. Connect the PC to the module's USB-C port with the serial chip
   ([module.md](../hardware/module.md) section 5.2). J1 may stay connected while mains is off (L-167, L-171). Flash with
   `python -m platformio run -e display-headless-n16r8 -t upload --upload-port COM3` (COM3 on the owner's PC). Always
   name the port, or PlatformIO may pick the BlackPill's.
3. Unplug the module's USB-C before mains goes back on. The controller update runs at the module's next start, before the
   startup mode is applied (section 2.4). It waits for Standby only if someone selects a mode during the check, or if the
   check takes over 60 s.

### 7.6 The BlackPill over the ST-Link, for recovery

The ST-Link is for recovering the BlackPill and for changing its bootloader, only when the owner asks, with the machine
unplugged at the wall:

```bash
python -m platformio run -e stm32-bootloader -t upload
python -m platformio run -e controller-stm32-blackpill-a -t upload
```

The second writes slot A as sequence 1 and erases slot B's first sector, so it also drops the fallback
([firmware-update.md](../architecture/firmware-update.md) section 11.5). Every release and test build also carries both
images for the ST-Link (section 8.1).

## 8. What the release script publishes and checks

`fork/scripts/release/release_fork.sh --help` lists the options: `--test`, `--dry-run`, `--ignore-tag-state` (dry run
only), `--build`, `--display ENV` (with `--test`), `--skip-web` (with `--build`), `--no-app-bundle`, `--build-dir DIR` (inside the checkout, not with `--build`), `--notes-file FILE`, `--draft`
and `--yes`. It never creates, moves or pushes a release's tag; for a test build it pushes the new tag and moves none.

### 8.1 The assets

| Asset | From | Use |
|---|---|---|
| `display-headless-n16r8-firmware.bin` | `.pio/build/display-headless-n16r8/firmware.bin` | The module. Its update downloads exactly this name (`GM_OTA_DISPLAY_FIRMWARE`). The web UI and the controller's two slot builds are inside it. |
| `display-headless-n16r8-factory.bin` | `fork/scripts/build/merge_module_image.py` over the env's `bootloader.bin` and `partitions.bin`, `docs/boot_app0.bin` and the image above | The module's first install over USB, from Gaggiuino or a blank module, written at `0x0`. The site's flash page writes it ([fork/site/](../../site/README.md)); `.github/workflows/fork-pages.yml` copies the last few versions' files onto the site. Never downloaded by the module. |
| `display-wide-191-firmware.bin`, `display-wide-191-factory.bin` | the same from `env:display-wide-191` | The same two for the [wide touch display](../hardware/wide-display.md) in the module's place. The site does not offer its factory image. |
| `controller-stm32-blackpill-bootloader.bin` | `.pio/build/stm32-bootloader/firmware.bin` | The BlackPill's bootloader, for the ST-Link at `0x08000000`. Recovery only. |
| `controller-stm32-blackpill-slot-a.bin` | `fork/scripts/build/gm_slot_header.py` over the slot A build the display images hold (`src/display/controllerimages/controller-a.bin`) | Slot A, header (sequence 1, confirmed) and image, for the ST-Link at `0x08004000`; erase sector 6 (`0x08040000`) as well, as `pio run -e controller-stm32-blackpill-a -t upload` does. Recovery only. |
| `app-web.zip`, `app-web.json` | `web/scripts/package-app-bundle.sh`, built at staging with `APP_RELEASE_REPO` set to the fork and the tag as the bundle's version | The phone app's web UI and the manifest its live update reads (section 10). Not in a test build; `--no-app-bundle` skips it for a release. |
| `mateuino.apk` | the `fork-apk.yml` workflow, a few minutes after a release is published | The fork's phone app (section 10). Not made by the script, and not for test builds, which are pre-releases. |

There is no controller image without the bootloader: the BlackPill runs the bootloader and its slots, and such an image,
written at `0x08000000`, would remove them. There is no `filesystem.bin` either: the firmware formats LittleFS
when it cannot mount it. The factory image ends with the app, so it leaves LittleFS and the second app slot as they were.
It erases the module's settings (Wi-Fi, PID, autotune result, calibration), even when the flasher's own erase is declined:
its gaps are 0xFF, and one of them covers the settings' partition (NVS).

The release's text is `RELEASE_NOTES.md`, generated in the staging folder unless `--notes-file` gives one: the commit,
what each file is for, a warning that the controller switches a mains heater with pointers to the mains rules, this
runbook and rollback.md, the licence, and each file's SHA-256.

### 8.2 The checks

Each check prints `ok`, `WARN`, `FAIL` or, in a dry run, `TODO`. Any `FAIL` stops the script before it stages or
publishes anything; `--build` runs only when the checks before it passed.

- **What and where.** A release's tag matches the scheme (section 3.1); a test build's is made by the script. The target
  is `origin` (`git remote get-url origin`), never upstream: the script stops if it is `jniebuhr/gaggimate` or the same
  URL as `upstream`.
- **The commit.** The tree is clean, untracked files included (ignored ones are not counted). For a release, the tag
  exists, points at HEAD, and `git describe --tags --dirty --match "v*"` (test builds' tags left out) prints exactly the
  tag. A test build is stamped through `GM_BUILD_VERSION`.
- **The two display images,** the module's and the wide display's, each on its own. It starts with the ESP image byte
  `0xe9`. `src/display/webassets/web_ui.bin` is the real bundle, not the 1-byte stub a bare build links in, is older than the image, and the link map shows that the image embeds all of
  its bytes. The image holds `github.com/<owner>/gaggimate/releases/` and the asset name, holds no
  `jniebuhr/gaggimate/releases`, and holds the version as a whole C string, so an image built at `<tag>-1-g...` or
  without tags fails.
- **The controller inside each.** `controller_images.h` lists two images; `fork/scripts/build/embed_controller_images.py
  --check` accepts the pair (a slot A and a slot B build from one build, each fitting its slot); both carry the module's
  version; neither is newer than the display's image; and that image holds both, byte for byte. A display image built
  without them fails, since it would never update the BlackPill.
- **The bootloader.** Between 1 KiB and 16 KiB (sector 0), with a Cortex-M vector table: the stack pointer in RAM and the
  reset vector in sector 0, inside the file. It carries no version stamp, so without `--build` the script warns that
  nothing shows it is this commit's build.
- **GitHub Actions.** Every workflow under `.github/workflows/` that publishes releases (`release-action`,
  `nightly-release`, `action-gh-release`, or `gh release create|upload|edit|delete`) is disabled on the fork, or Actions
  are off (section 8.3). An active one fails the run, a dry run included; without `gh` a dry run only warns.
- **On origin.** A release's tag is there and points at HEAD; in a dry run a missing push is a `TODO` with the command. A
  test build's tag is pushed by the script. No release of that tag exists yet (for a test build, see section 5).

`--dry-run --ignore-tag-state` runs all of it before a tag exists, reporting the tag, commit and stamp checks as warnings.
It cannot be combined with a real run.

### 8.3 GitHub Actions on the fork

Actions are on for the fork. The fork's own workflows (`fork-*.yml`) are not checked by the release script; `fork-apk.yml`
publishes the APK and nothing else. Upstream's publishing workflows are disabled through the API, with their files unchanged.
`gh workflow list --all -R pvyleta/gaggimate` shows the states (read on 2026-12-24):

| Workflow | Runs on | State | What a pushed `v*` tag does |
|---|---|---|---|
| `build.yml` (upstream) | every pushed `v*` tag | `disabled_manually` | Nothing. Enabled, it would build upstream's stock images and update the release of that tag with them (`allowUpdates: true`). |
| `build-nightly.yml` (upstream) | every push to `master` | `disabled_manually` | Nothing. Enabled, it would move `nightly` to `master` and replace the nightly release with upstream's images. |
| `pr-flash.yml` (upstream, "Deploy PR Preview") | pull requests | `disabled_manually` | Nothing. |
| `check.yml` (upstream) | every push, tags included, and pull requests | active | Static analysis of the stock envs; publishes nothing. |
| `ota-testbench.yml` (upstream) | every push, tags included, and pull requests | `disabled_manually` | Nothing. Fork CI's `native` job runs the same tests. |
| `fork-ci.yml` | pull requests and pushes to `master` | active | Nothing. |
| `fork-apk.yml` | a published release, by hand, and pull requests that touch the app | active | Nothing: it runs when the release is published, and attaches the APK to that release (section 10). |
| `fork-pages.yml` | pushes to `master` that change the install guide, a published release or test build, and by hand | active | Nothing: it runs when the release is published, and puts its files on the site's flash page. |
| `fork-sim-nightly.yml` | a nightly schedule, and by hand | active | Nothing. |
| `fork-coderabbit.yml` | pull requests into `master` and `feature/**` | active | Nothing. |
| `fork-pr-conflicts.yml` | every pushed branch, and by hand | active | Nothing: it does not run for tags. |
| `fork-upstream-reviews.yml` | an hourly schedule, and by hand | active | Nothing. |
| `claude-review.yml` | pull requests | active | Nothing. |
| `claude.yml` | comments and reviews | `disabled_manually` | Nothing. |
| CodeQL default setup | the default branch, pull requests and a weekly schedule | active | Nothing. |

So a pushed tag, a test build's included, starts one read-only run, `check.yml`. Do not enable upstream's three again
without guarding them in their files. A new workflow file is active from the push that brings it, so after an upstream merge that
adds one that publishes releases, the release script fails until it is disabled: the owner disables it right after that
push (`gh workflow disable <file> --repo pvyleta/gaggimate`).

## 9. Background

### 9.1 Why the tags look as they do

- **Not the fork's own patch numbers** (`v1.10.1`, ...): upstream ships patch releases too (`v1.7.3`, `v1.8.1`), so the
  names would clash, and after a merge of upstream's own 1.10.1 the number would no longer say which upstream the build
  is on. Upstream never uses the `-mateuino` suffix. The name is the owner's choice (ADR 40).
- **`N` is glued to the word:** the parser (`lib/OTA/src/semver_extensions.cpp`) splits on dots, so `-mateuino.1` and
  `-mateuino.2` would both read as `-mateuino` and compare equal, and no update would ever be offered.
- **Test builds carry no build number and are installed by tag** (owner, 2026-12-08, ADR 19): a commit hash says nothing
  about age, so a test build cannot be ordered against another version (section 9.2).

### 9.2 How the module orders versions

The module offers an update when `update_required()` (`lib/OTA/src/common.cpp`) finds the published version above the
running one, comparing what `from_string()` and `semver_compare()` (`semver_extensions.cpp`, `semver.c`) make of them.
`test/fork/test_ota_version_order` runs those files unchanged on the host and pins these results:

- Releases order by `N`, as numbers: `mateuino2` above `mateuino1`, `mateuino10` above `mateuino9`. A new upstream
  base is above everything on the old one: `v1.11.0-mateuino1` above `v1.10.0-mateuino9` and the builds after it.
- A build after a tag, `v1.10.0-mateuino1-<n>-g<sha>`, reads above that tag and below the next release. Two such builds
  order by `n`, as numbers (`-12-` above `-3-`, `-10-` above `-9-`), whatever their hashes. A `-dirty` build reads above
  its commit and below the next one.
- The same stamp is never offered again, so two images of the same commit cannot replace each other.
- **Test builds do not order among themselves.** `compare_prerelease()` in `semver.c` reads the hash as text, so a test
  build is above or below another test build by the accident of its hash. Hence install by tag. A release does order
  against them: its word starts with `m`, after the `g` of every hash, so a release is above every test build of its
  base. The module still offers the latest release to a module that runs a test build (section 2.2), whatever its word
  since ADR 42; a test build from before ADR 40 knows only the `gaggifree` word, and one from before ADR 42 only
  `mateuino`. The first `-mateuino1` is above the retired `-gaggifree<N>` names too, so a module still on one of them is offered it.
- An untagged build, `v0.0.0-g<sha>`, reads below every release. Two untagged builds order by the text of their hashes,
  not by age: a digit ranks below a letter, and digit runs compare as numbers.
- A build after upstream's tag (`v1.10.0-87-g<sha>`, in a clone with upstream's tags and no fork tag) reads below every
  fork release. Unlike standard semver, this library ranks a suffixed version above the plain one (`1.10.0-mateuino1`
  above `1.10.0`): harmless, since every fork version carries a suffix and the module reads the fork's releases only.
- Every 23-character cut of these stamps still parses (section 3.2).

### 9.3 Why a local script

Releases are made by hand with `release_fork.sh`, not by a workflow. Upstream's `build.yml` and `build-nightly.yml` sign
images with a key the fork does not have, build upstream's three images and push them to upstream's update server, so they
are no base for this, and they stay disabled (section 8.3). Upstream's `scripts/release.sh`, a script for one-off builds,
refuses `v<digits>` tags and is not used. `.gitattributes` keeps `*.sh` files LF in the working tree, so the script runs
under Git Bash even with `core.autocrlf=true`.

### 9.4 What covers this

- Host tests: `test/fork/test_ota_version_order` (the ordering), `test/fork/test_ota_install_tag` (the tag shapes, when
  an install is allowed, and what a module running a test build is offered), `test/fork/test_ota_start_gate` (the gate
  before Update).
- The display simulator: `InstallByTagTests` in `fork/scripts/sim_tests/test_display_sim.py`. `bash fork/scripts/sim.sh
  run --headless --ota-offer` makes the simulator's update check offer an update for both boards. The simulator downloads
  nothing, so a real download and the restart are not covered there.
- On the machine (BENCH): the first release installed over Wi-Fi, off mains, on 2026-12-08 (L-179); the controller update
  through the module off mains on 2026-12-08 (T-32, L-171) and on mains (L-180); a test build installed by tag, the way
  back by tag and the gate's refusals on 2026-12-09 (L-T92-1, [lab notebook](../lab-notebook/2026-12-09.md)); the module's rollback, off mains on 2026-12-11 (section 2.5).

## 10. The phone app (APK)

The GaggiMate phone app is upstream's web app (`web/`) wrapped with Capacitor, and its source is in this repository
(`web/android`, `web/capacitor.config.json`, `web/src/app/`). The store app bundles its own copy of the web UI and
updates it from **upstream's** releases, so it never shows the fork's pages. The fork builds its own APK, which updates
its UI from **this fork's** releases (#325, #322).

### 10.1 What differs from the store app

| | Store app | Fork APK |
|---|---|---|
| Application id | `eu.gaggimate.mobile` | `eu.gaggimate.mobile.mateuino` (build type `fork`, `applicationIdSuffix`), so both install side by side |
| Name | GaggiMate | MateUino (`web/android/app/src/fork/res/values/strings.xml`); the project is "GaggiMate firmware for Gaggiuino hardware" |
| Signed with | upstream's key | the fork's own key (section 10.2); Android refuses to update an app signed with another key |
| Live UI update reads | `jniebuhr/gaggimate` releases | `pvyleta/gaggimate` releases (`APP_RELEASE_REPO`, read in `web/vite.config.js`, used in `web/src/app/updates.js`). It has no nightly channel there: that channel finds nothing and the app keeps its UI. |
| Version | upstream's | `v<X.Y.Z>-mateuino<N>` gives versionName `X.Y.Z.N` and versionCode `X*1000000 + Y*10000 + Z*100 + N` (N and Z stay below 100; the workflow fails otherwise). A test build's APK (by hand only) is `X.Y.Z.0` with the code of build 99, so it installs over any release of that upstream version, but then the next release of that version is refused as a downgrade until the app is uninstalled (its saved machines go with it). Install a test-build APK only when you must. |

The name and logo: the licence (CC BY-NC-SA 4.0) lets anyone share and change the app with credit, non-commercially and
under the same licence, but it does not grant the GaggiMate name or logo. That holds whether or not the app is on
Google Play, so the fork's app has a name of its own and says it is unofficial. The icon is upstream's for now (UNVERIFIED
whether upstream allows reusing it; replace it before the app is shared widely).

### 10.2 The signing key (once, by the owner)

The key is the owner's and stays out of the repository. Make it on the PC and keep a copy somewhere safe: without it no
later APK can update the installed app.

```bash
keytool -genkeypair -v -keystore mateuino.jks -alias mateuino -keyalg RSA -keysize 4096 -validity 10000
base64 -w0 mateuino.jks > mateuino.jks.b64     # Git Bash; keytool asks for the passwords and a name
gh secret set MATEUINO_KEYSTORE_BASE64 -R pvyleta/gaggimate < mateuino.jks.b64
gh secret set MATEUINO_KEYSTORE_PASSWORD -R pvyleta/gaggimate     # asks for the value
gh secret set MATEUINO_KEY_ALIAS -R pvyleta/gaggimate             # mateuino
gh secret set MATEUINO_KEY_PASSWORD -R pvyleta/gaggimate
```

Then record the secrets in [environment.md](../development/environment.md) with the date.

### 10.3 What a release does

1. `release_fork.sh` builds the app's web bundle and attaches `app-web.zip` and `app-web.json` (section 8.1). A phone
   with the fork APK finds them under `releases/latest` and takes the new UI at its next check, with no new APK.
2. When the release is published (not a test build), `fork-apk.yml` builds the `fork` build type from the release's tag,
   checks the application id, name and signature, and attaches `mateuino.apk` to the release. If the secrets of
   section 10.2 are missing it fails and says so; set them and run the workflow again from Actions with the tag.
3. A new APK is needed only when native code changes: `web/android` or a Capacitor plugin, also by an upstream merge. The
   pull request that changes it sets `forkAppMinVersion` in `web/package.json` to the version of the release that will
   carry it (`1.10.0.3` for `v1.10.0-mateuino3`). `app-web.json` carries it as `minForkAppVersion`, and an older fork APK
   then keeps its UI and says in App Settings that it needs a newer app. The value stays until the next such change;
   `1.10.0.0` lets every fork APK through. Leave `appMinNativeVersion` to upstream: it counts in the store app's
   versions.

   The check is in the UI that the phone runs, and the UIs of `-mateuino1` and `-mateuino2` do not have it: a phone still
   on one of them takes any newer UI.

A pull request that touches the app builds an unsigned APK only to check that the build still works.

### 10.4 Installing

Open the release on the phone, download `mateuino.apk`, and allow the browser to install apps when Android
asks. It is a second app next to the store one. Then add the machine in the app by its address, as in the store app. iOS
is not supported: installing outside the App Store needs a paid Apple developer account.

Status: the unsigned build passed in CI on 2026-12-11 (application id and name checked with `aapt2`). The signed APK, its
release attachment and the app on a phone are UNVERIFIED until the owner has set the secrets and installed the first one.
