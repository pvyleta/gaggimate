# RELEASES: how the module finds updates, and how this fork publishes them

Written by T-02 (2026-12-06); T-03 added section 4 and `fork/scripts/release/release_fork.sh`. T-34 (2026-12-08) brought the file up to
date for D-17: the controller's slot builds inside the module image, the ST-Link images, the nightly mode, the ordering
tests and what a pushed tag starts on the fork. T-60 (2026-12-08, D-19) removed the fork's nightly mode and added test
builds, installed by their tag.

**Status (2026-12-08):** releases are back (D-17, which replaces D-14). The first, `v1.10.0-gaggifree1`, was
installed on the module over Wi-Fi (L-179), and one module release also brings the BlackPill's controller along (SQ-02).
There is no nightly (D-19): a change that needs the machine goes out as a **test build**, a pre-release named after its
commit, which an agent publishes and installs itself. **Install by tag (T-60) is built and host-tested, not on the
machine yet** (L-184): the module there takes it with one more release first (section 1).

## 1. What the module does

`env:display-headless-n16r8` is built with three flags (`fork/platformio.ini`), read in
`src/display/plugins/WebUIPlugin.h` and `lib/OTA/src/GitHubOTA.h`:

| Flag | Value in `display-headless-n16r8` | Default (stock envs) |
|---|---|---|
| `GM_OTA_RELEASE_URL` | `https://github.com/pvyleta/gaggimate/releases/` (the fork) | `https://github.com/jniebuhr/gaggimate/releases/` |
| `GM_OTA_DISPLAY_FIRMWARE` | `display-headless-n16r8-firmware.bin` | `display-headless-firmware.bin` (`display-firmware.bin` without `GAGGIMATE_HEADLESS`) |
| `GM_OTA_NO_CONTROLLER_UPDATE` | set | not set |
| `GM_OTA_INSTALL_TAG` | set | not set |

`GM_OTA_DISPLAY_FILESYSTEM` can be overridden too; the web UI ships inside the app image, so
that asset is never downloaded and the env leaves it alone.

**The module's own update** (Update in the web UI or the app) uses upstream's `latest` channel (L-174,
`lib/OTA/src/GitHubOTA.cpp`): it requests `<GM_OTA_RELEASE_URL>latest`, reads the `.../tag/<tag>` redirect, parses the tag
after its `v` as a version and downloads `.../download/<tag>/<GM_OTA_DISPLAY_FIRMWARE>`. GitHub's `releases/latest` is the
newest release that is neither a draft nor a pre-release, so this never sees a test build. It offers the update only when
that version is above the version stamped in the running image (section 2); a module that runs a test build is always
offered the latest release, as the way back. With no release on the fork nothing is offered. Upstream's `nightly` channel
is still in the web UI's update settings, and the fork publishes nothing there.

**Install by tag** (`GM_OTA_INSTALL_TAG`, `lib/OTA/src/OtaTag.h`): the WebSocket request `req:ota-start` with a `"tag"`
installs `.../download/<tag>/<GM_OTA_DISPLAY_FIRMWARE>`, whatever its version, test builds included. It accepts only the
two tag shapes of section 2, and only in Standby with no process, autotune or other update. A refusal is the event
`evt:ota-refused` with the tag, the request's `rid` and the reason; a failed download is phase 5 in `evt:ota-progress`. `res:ota-settings`
says `installTag: true`. There is no password: anyone on the Wi-Fi can send it,
and gets only what the fork has published, older releases and test builds included.

With `GM_OTA_NO_CONTROLLER_UPDATE` upstream's controller update (an ESP32 image sent over the link) is never
offered, reported or attempted; see L-145 for where this is enforced. The controller comes with the module instead (next
section).

### How the controller is updated since SQ-02 (2026-12-08)

The module carries the controller. `display-headless-n16r8` embeds the two slot builds of its own commit
(`-DGM_CONTROLLER_SLOTS`, firmware-update.md section 11.3), and at each start it brings the BlackPill to them over J1: it asks
the controller which build runs, and sends the build for the free slot, or switches back with no transfer when the other slot
already holds it. The new image runs on trial and confirms itself after 60 s; a crashing or never-confirmed image is reverted
and not sent again. Benched on the machine on 2026-12-08 (T-32; L-171 in lab-notebook/2026-12-08.md). Since T-35 (firmware-update.md section 8.3)
the module keeps the machine in Standby until that check has decided, for at most 60 s, and only then applies the startup mode
(the owner's is Brew): the update goes ahead at once, and the machine enters Brew as soon as the new build answers.

So a controller update is a module update, and a release carries both (section 4).

### Updating the module

**Over Wi-Fi** (mains-test-rules.md section 3 rule 4). The module needs internet for this: the home Wi-Fi, not its own access point
(D-17).

- **A test build or a release, by its tag:** `python fork/scripts/bench/gm.py update <tag>`. It refuses while a process runs,
  puts the machine in Standby, installs, waits until both boards report the tag, holds Standby while the module would
  apply its startup mode, and then restores Standby or Brew, unless someone changed the mode meanwhile (then it leaves
  the machine as it is and says why). `gm.py update` alone shows both versions.
- **The latest release:** Update in the web UI or the app, or `gm.py update --latest` (which also sets the module's
  update channel to `latest`). From the web UI, as upstream: the
  module does not check for a running process or go to standby first (T-55 proposes it).
- **A module without install by tag** (`v1.10.0-gaggifree1`, on the machine on 2026-12-08) takes only a release. Publish
  `v1.10.0-gaggifree2` (commit `3fb04eb`, published 2026-12-09, has T-60), then `gm.py update --latest` or Update in the web UI. Once.

The module restarts on the new image, and at that start brings the controller to the build it carries (above). It keeps
the new image at once, with no rollback (D-17; T-56 proposes it), so an image that does not boot or join Wi-Fi needs USB.

**Over USB**, the fallback:

1. `scripts/build_webui.sh`, then `fork/scripts/build/build_controller_images.sh`, then
   `python -m platformio run -e display-headless-n16r8`, all from the same clean commit (the build stops if the images carry
   another version stamp). `fork/scripts/release/release_fork.sh --dry-run --build --ignore-tag-state <any tag>` does the same and checks
   the result.
2. Flash the module over its USB-C port with the machine unplugged at the wall (`--upload-port COM3`). J1 may stay connected
   while mains is off (L-167, L-171).
3. Unplug the module's USB-C before mains goes back on. The controller update runs the next time the module starts, before
   the startup mode is applied. It waits for Standby only if the owner selects a mode during the check, or if the check takes
   over 60 s.

The ST-Link stays the way to recover the BlackPill or to change its bootloader (`-e stm32-bootloader`, then
`-e controller-stm32-blackpill-a`; that upload also erases slot B). Each release also carries both images for it (section 4).

## 2. Tag scheme for the fork (owner's choice, 2026-12-07; in use again since 2026-12-08, D-17)

Between D-14 (2026-12-07) and D-17 (2026-12-08) the fork made no tags or releases, and the local tag `v1.10.0-gaggifree1`
was deleted unpushed. The scheme below is the one the owner chose before that.

- Tags and release names are `v<upstream X.Y.Z>-gaggifree<N>`, for example
  `v1.10.0-gaggifree1`. `X.Y.Z` is the newest upstream release contained in the merged upstream
  commit (on 2026-12-08: `v1.10.0`, 2026-11-18; `master` sits on upstream `master` `459b16f`). `N` is the owner's own build
  number on that base: bump it for every fork release, and start again at 1 after merging a new upstream release
  (`v1.11.0-gaggifree1`). The first release is `v1.10.0-gaggifree1`, unless an upstream merge brings a newer upstream
  release first.
- Why not the owner's own patch numbers (`v1.10.1`, ...): upstream ships patch releases too
  (`v1.7.3`, `v1.8.1`), so the names would clash, and after a merge of upstream's own `1.10.1`
  the number would no longer say which upstream the build is on. Upstream never uses the
  `-gaggifree` suffix.
- Why `N` is glued to the word: the parser (`lib/OTA/src/semver_extensions.cpp`) splits on
  dots, so `-gaggifree.1` and `-gaggifree.2` both read as `-gaggifree` and compare equal: no
  update would ever be offered.
- Give a release the "latest" mark in GitHub, not "pre-release" or "draft": `releases/latest`
  skips those, whatever the tag looks like. A test build is the opposite: a pre-release, never "latest".
- **Test builds** are `v<upstream X.Y.Z>-g<sha7>`, for example `v1.10.0-g1a2b3c4`: upstream's number and the commit, with
  no fork build number (owner, 2026-12-08, D-19). The release script makes the name, taking the highest X.Y.Z among the
  `v*` tags merged into HEAD. `scripts/auto_firmware_version.py` leaves their tags out of every other build's version.
- Release images must be built from the tagged, clean commit, so `git describe --tags
  --dirty --match "v*"` prints exactly the tag. A CI image built without tags (a shallow
  checkout) stamps an empty version and would offer the same release again after every update.
  `fork/scripts/release/release_fork.sh` (section 4) refuses unless `git describe` equals the tag and the
  image carries that exact version string.
- A shallow clone like this one has none of upstream's `v*` tags: without a fork tag the stock envs stamp an empty version
  (L-159), the fork's two envs `v0.0.0-g<sha>` (L-166). The fork on GitHub does hold upstream's tags (`v1.10.0` and older,
  and an old `nightly` at `459b16f`), copied when it was forked; it has no releases. In a full clone `git describe` takes
  the nearest tag, so a fork tag on or before the built commit wins over upstream's.

### How the module orders these stamps

Tested on the host by `test/fork/test_ota_version_order` (T-34, 2026-12-08: 11 cases, all pass; three deliberate mutations of the
comparison were all caught). It runs the module's own `semver_extensions.cpp` and `semver.c` unchanged and asks what
`update_required()` asks: is the published version above the running one? Results (L-174):

- Releases order by `N`, as numbers: `gaggifree2` above `gaggifree1`, `gaggifree10` above `gaggifree9`. A new upstream base
  is above everything on the old one: `v1.11.0-gaggifree1` above `v1.10.0-gaggifree9` and its later builds.
- A build after a tag, `v1.10.0-gaggifree1-<n>-g<sha>`, reads above that tag and below the next. Two such builds order by `n`,
  as numbers (`-12-` above `-3-`, `-10-` above `-9-`), whatever their hashes. A `-dirty` build reads above its commit and
  below the next commit.
- The same stamp is never offered again, so two images of the same commit cannot replace each other.
- **Test builds do not order.** The comparison reads the hash as text, against another test build and against a release
  alike. So a module installs them by tag only, and offers the latest release to a module that runs one (section 1).
- An untagged build `v0.0.0-g<sha>` reads below every release. The module on the machine (`v0.0.0-g8edc163`, L-171) is
  therefore offered the first release. **Two untagged builds order by the text of their hashes, not by age** (a digit ranks
  below a letter, digit runs compare as numbers).
- A build after upstream's tag (`v1.10.0-87-g<sha>`, a clone with upstream's tags and no fork tag) reads below every fork
  release. Unlike standard semver, this library ranks a suffixed version above the plain one (`1.10.0-gaggifree1` above
  `1.10.0`): harmless, since every fork version carries the suffix and the module reads the fork's releases only.
- The stamp of a build after a tag is longer than the 23 characters of the controller's version that cross J1 in `SystemInfo.version`
  (L-166). Every 23-character cut of the scheme still parses, so the module does not restart over it. The System page shows
  the cut stamp; the start-up update compares the full stamp, which `INFO` carries in 64 bytes (`UartOtaSlots.h`). A
  test build's stamp is 16 characters and crosses whole.

## 3. Facts and limits

- The check only reads the fork's releases, so version numbers need to be monotonic within
  the fork only.
- mains-test-rules.md section 3 rule 4: updates over Wi-Fi come from the fork's releases only, with no process running. USB (COM3) and
  the ST-Link stay the fallback.
- The module needs internet to update: the home Wi-Fi, not its own access point. It keeps the new image at once (D-17;
  T-56 proposed).
- Every release and test build is public (the owner's choice, D-17, D-19). Test builds accumulate as pre-releases; nothing
  deletes them.
- Install by tag has not run on the machine yet (L-184).

## 4. Publishing on the fork (T-03, T-34)

Done by hand with a local script, `fork/scripts/release/release_fork.sh` (`.gitattributes` keeps it LF in the working tree, so it runs
under Git Bash even with `core.autocrlf=true`); there is no workflow. Upstream's `build.yml` and `build-nightly.yml` are
disabled on the fork (below): they sign images with a key the fork does not have, build three upstream images and push to
upstream's update server, so they are not a base for this. `scripts/release.sh` is upstream's one-off script and refuses
`v<digits>` tags, so it is not used either.

### What a release carries

| Asset | From | Use |
|---|---|---|
| `display-headless-n16r8-firmware.bin` | `.pio/build/display-headless-n16r8/firmware.bin` | The module. Its update downloads exactly this name (`GM_OTA_DISPLAY_FIRMWARE`). The web UI and the controller's two slot builds are inside the image. |
| `controller-stm32-blackpill-bootloader.bin` | `.pio/build/stm32-bootloader/firmware.bin` | The BlackPill's bootloader, for the ST-Link at `0x08000000`. Recovery only. |
| `controller-stm32-blackpill-slot-a.bin` | `fork/scripts/build/gm_slot_header.py` over the slot A build the module image holds (`src/display/controllerimages/controller-a.bin`) | Slot A, header (sequence 1, confirmed) and image, for the ST-Link at `0x08004000`; erase sector 6 (`0x08040000`) as well, as `pio run -e controller-stm32-blackpill-a -t upload` does. Recovery only. |

The old `controller-stm32-blackpill-firmware.bin` (the image without the bootloader, at `0x08000000`) is gone: since T-32 the
BlackPill runs the bootloader and its slots, and that image would remove them. No `filesystem.bin`, partition or ESP32
bootloader assets: the module never downloads them, and its first install is over USB.

### A release (owner, in Git Bash, in the main checkout)

1. Get to a clean commit on `master` with everything committed, merged through its pull request.
   Run the BlackPill sim's whole suite on it, the slow tests included, which pull requests leave out
   (`fork/sim-stm32/README.md`): `gh workflow run fork-sim-nightly.yml -R pvyleta/gaggimate`, then `gh run watch -R
   pvyleta/gaggimate` until it passes (about 15 minutes). Started by hand it always runs, where the nightly skips a
   commit that changed nothing the sim is made from.
2. Tag it (annotated): `git tag -a v1.10.0-gaggifree1 -m "v1.10.0-gaggifree1"` (section 2 for the name). The tag is the
   owner's decision. `git describe --tags --dirty --match "v*"` must now print exactly that tag.
3. Build and check without publishing: `fork/scripts/release/release_fork.sh --dry-run --build v1.10.0-gaggifree1`. It builds the web UI,
   the controller's slot builds (`fork/scripts/build/build_controller_images.sh`), the bootloader and the module from that commit,
   checks them (below), stages the assets in `out/fork-release/<tag>/` and prints the tag push as `TODO` and the
   `gh release create` command it would run.
4. Push the tag, which makes it and its commit public: `git push origin v1.10.0-gaggifree1`. On the fork this starts only
   checks that publish nothing (below). The script never pushes; it passes `--verify-tag` to `gh`, so the release uses the
   tag already on the fork and cannot create one from the wrong commit.
5. Publish: `fork/scripts/release/release_fork.sh v1.10.0-gaggifree1` (no `--build`: it checks and stages the images step 3 built). Add
   `--draft` to create it unpublished and press Publish in GitHub after a look; a draft is invisible to the module. It asks
   you to type the tag (`--yes` skips that, for an agent the owner told to publish), needs `gh auth login` done, and
   refuses to overwrite an existing release of that tag. Right before publishing it reads the tag on the fork again and
   stops if the tag moved meanwhile. The release is marked "latest", which is what `releases/latest` finds.
6. Update the module (section 1).

### A test build

For a change that has to be tried on the machine. An agent publishes one without asking (AGENTS.md hard rule 5). Installing
it waits for the owner's yes when it changes the controller, the J1 link or the module's process code against the build
the machine runs: `python fork/scripts/dev/install_needs_owner.py <running tag> <new tag>` decides (hard rule 5,
D-T80-1).

The build is named after the `v*` tags merged into HEAD. A shallow or tag-less checkout may have none (`sync_master.sh`
fetches no tags), and the script then stops: fetch the newest release tag (`git fetch origin tag v1.10.0-gaggifree<N>`),
and if its commit is still not part of the history, deepen it (`git fetch --deepen=200 origin master`).

1. Commit. The commit need not be on `master`: the tag push takes it along.
2. In Git Bash: `fork/scripts/release/release_fork.sh --test --build`. It names the build (for example `v1.10.0-g1a2b3c4`), builds the
   web UI, the controller's slot builds, the bootloader and the module with that stamp, checks them as for a release,
   pushes the tag and publishes the pre-release. It asks nothing. Add `--dry-run` to publish and push nothing. Running it
   again for a published commit says so and stops.
3. `python fork/scripts/bench/gm.py update <tag>` installs it (section 1).
4. To go back: `gm.py update v1.10.0-gaggifree<N>`, or Update in the web UI.

### What a pushed tag starts on the fork (VERIFIED 2026-12-08 with `gh api`)

Actions are on for the fork since T-38's first step (2026-12-08), which disabled upstream's publishing workflows through the
API and left their files unchanged:

| Workflow | Runs on | State on the fork | What a pushed `v*` tag does |
|---|---|---|---|
| `build.yml` (upstream) | every pushed `v*` tag | `disabled_manually` | Nothing. Enabled, it would build upstream's stock images and update the release of that tag with them (`allowUpdates: true`). |
| `build-nightly.yml` (upstream) | every push to `master` (not the `nightly` tag) | `disabled_manually` | Nothing. Enabled, it would move `nightly` to `master` and replace the nightly release with upstream's images. |
| `pr-flash.yml` (upstream) | pull requests | `disabled_manually` | Nothing. |
| `check.yml` (upstream) | every push, tags included, and pull requests | active | Static analysis of the stock envs; publishes nothing. |
| `ota-testbench.yml` (upstream) | every push, tags included, and pull requests | active | The OTA test bench; `contents: read`, publishes nothing. |
| `fork-ci.yml` (the fork's, T-38) | pull requests and pushes to `master` | active | Nothing. |
| CodeQL default setup (T-38) | the default branch, pull requests and a weekly schedule | active | Nothing. |

So a tag push starts two read-only check runs. `gh workflow list --all -R pvyleta/gaggimate` shows the states. Do not
enable upstream's three again without guarding them in the files. The release script finds every workflow under
`.github/workflows/` that publishes releases (`release-action`, `nightly-release`, `action-gh-release` or `gh release`) and
fails, in a dry run too, unless each is disabled on the fork (or Actions are off). After an upstream merge that adds such a workflow, it fails
until the owner disables it; a new workflow file is active from the push that brings it, so disable it right after that push.
The older note here (T-03, 2026-12-06) expected a failing `build.yml` run on the first tag; HANDOVER said Actions were off.
Both were out of date.

### What the script checks (`fork/scripts/release/release_fork.sh --help`)

- What and where: a release tag matches `v<X>.<Y>.<Z>-gaggifree<N>` (section 2); a test build's is made by the script.
  The target is `origin` (read with `git remote get-url origin`), never `upstream`: it stops if that is
  `jniebuhr/gaggimate`.
- The commit: the tracked files are clean. A release: the tag exists and points at HEAD, and `git describe --tags --dirty
  --match "v*"` (test tags left out) prints exactly the tag. A test build is stamped through `GM_BUILD_VERSION`. `--build`
  runs only when these pass.
- The module image: starts with the ESP image byte `0xe9`; `src/display/webassets/web_ui.bin`
  is the real bundle, not the 1-byte stub, is older than the image, and the link map shows the
  image embeds all of its bytes; the image holds `github.com/<owner>/gaggimate/releases/` and
  the asset name, holds no `jniebuhr/gaggimate/releases`, and holds the tag as a whole C string, so a build at
  `<tag>-1-g...` or without tags fails.
- The controller inside it: `controller_images.h` lists two images, `fork/scripts/build/embed_controller_images.py --check` accepts the
  pair (slot A and slot B builds that fit their slots, from one build), both are stamped with the same version as the
  module, neither is newer than the module image, and **the module image holds both, byte for byte**. A module built without
  them fails (it would never update the BlackPill).
- The bootloader: at most sector 0 (16 KiB), a Cortex-M vector table with the reset vector in sector 0. It carries no
  version stamp, so without `--build` the script warns that nothing shows it is this commit's build.
- Upstream's publishing workflows are disabled on the fork (above).
- On origin: a release's tag points at HEAD; in a dry run a missing push is a `TODO` with the command, not a failure. A
  test build's tag is pushed by the script. A release of that tag must not exist yet.
- Then it stages the assets in `out/fork-release/<tag>/` (git-ignored) with `RELEASE_NOTES.md` (the commit, what
  each file is for and its SHA-256; or use `--notes-file`), and runs or prints the `gh` commands.

`--dry-run --ignore-tag-state` runs all of it before a tag exists, reporting the tag and stamp checks as warnings; it cannot
be combined with a real run.

### What was tested

- **T-03, 2026-12-06:** against the builds in `.pio/build` at HEAD, with no tag: the dry run refused; `--dry-run
  --ignore-tag-state` passed the rest and printed the command; synthetic images were refused for an upstream release URL, a
  non-Cortex-M controller file, a `v2.0.0-1-g...` stamp and the 1-byte web UI stub. `--build --skip-web` ran PlatformIO.
- **T-34, 2026-12-08:** see L-177. Not run: a real publish, a tag push, and a module updating from a release (SQ-05
  stage 2).

## Facts to fold in (from the architecture docs' cleanup, #209)

Moved here on 2026-12-10 as they were recorded; this doc's own cleanup folds them into its text.

### L-166

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (host parser, builds, live versions); the new stamp is not flashed yet

**Untagged builds of the fork's two envs are stamped with their commit (T-22, 2026-12-07).** `scripts/auto_firmware_version.py` keeps upstream's `git describe --tags --dirty --match "v*"`; when that prints nothing and the env sets `custom_version_fallback = commit` (only `controller-stm32-blackpill` and `display-headless-n16r8`), it stamps `v0.0.0-g` + `git describe --always --dirty --abbrev=7 --exclude "*"`, for example `v0.0.0-g45b37de-dirty` (15 characters clean, 21 dirty). **Why the `vX.Y.Z` shape:** at every boot `WebUIPlugin::setup` builds `GitHubOTA`, which parses its own version and, at `controller:ready`, the controller's, with `from_string(version.substring(1))` (`lib/OTA/src/semver_extensions.cpp`): it reads `numbers.at(1)` and `numbers.at(2)` after splitting on dots. Compiled on the host with the module's own source, `20fc70d` and `20fc70d-dirty` throw `std::out_of_range`; `v0.0.0-g20fc70d`, its `-dirty` form, a 23-character cut, the empty stamp and `v1.10.0-87-g20fc70d` parse (VERIFIED, host). On the module an uncaught throw aborts and restarts it (DERIVED), so a bare SHA would restart it at every boot. **Length:** the controller's version crosses J1 in `SystemInfo.version` (`max_size:24`, `lib/NanoPbComm/proto/gaggimate.options`, copied with `strlcpy`), so at most 23 characters reach the module. VERIFIED live on 2026-12-07: after T-27's flash at `86e934a` (built while the local tag existed) the module reported display `v1.10.0-gaggifree1-7-g86e934a` and controller `v1.10.0-gaggifree1-7-g8`. The commit stamp fits. **Stock envs:** the option is not set, so they stamp as before (empty in this clone). **Builds (2026-12-07, before the commit, so stamped `v0.0.0-g539e877-dirty`; web UI rebuilt with T-26):** `controller-stm32-blackpill` 158,196 B / 28,852 B and `display-headless-n16r8` 3,086,509 B / 83,180 B, each image holding the stamp once as a C string; stock `controller` 735,153 B / 61,812 B with an empty stamp, the baseline. All SUCCESS.

**Source:** T-22; D-14

### L-174

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (code: channels, URLs, upstream's nightly; host test: the ordering); DERIVED (pre-release reach)

**The module's update has two channels; the nightly one is how a pre-release reaches it (2026-12-08).** The web UI's update settings pick the channel (`WebUIPlugin.cpp:50`, `:308-310`). On `latest` the module asks `<GM_OTA_RELEASE_URL>latest`, follows the redirect to the newest release's tag and downloads from `.../download/<tag>/` (`GitHubOTA.cpp:40-60`, `common.cpp:9-25`). GitHub's `releases/latest` skips pre-releases and drafts (releasing.md section 2). On `nightly` it asks `<GM_OTA_RELEASE_URL>tag/nightly`, which does not redirect, so it reads `.../download/nightly/version.txt` and downloads from `.../download/nightly/` (`GitHubOTA.cpp:61-77`). On both it updates only when that version is above its own stamp. Upstream publishes its nightly as a rolling pre-release tagged `nightly` with a `version.txt` from `git describe` (`.github/workflows/build-nightly.yml:49`, `:177-183`). So a fork build published as the `nightly` pre-release reaches a module set to the nightly channel and stays invisible to one on `latest`. **Ordering, tested on the host (T-34, 2026-12-08)** by `test/fork/test_ota_version_order`, which runs the module's own `semver_extensions.cpp` and `semver.c` unchanged and asks what `update_required()` asks (11 cases pass; three deliberate mutations of the comparison were all caught): releases order by `N` as numbers (`gaggifree10` above `gaggifree9`), and a new upstream base is above everything on the old one; a build after a tag, `v1.10.0-gaggifree1-<n>-g<sha>`, reads above that tag and below the next, and two such builds order by `<n>` as numbers whatever their hashes; `-dirty` reads above its commit and below the next; the same stamp is never offered again, so two images of one commit cannot replace each other; a nightly reads above the release it was built after, so a module switched back from the nightly to `latest` takes only the next release (going back needs USB); an untagged `v0.0.0-g<sha>` reads below every release, so the module on the machine (`v0.0.0-g8edc163`) is offered the first one, **but two untagged builds order by the text of their hashes, not by age** (a digit ranks below a letter), so a nightly must be built after one of the fork's tags (`release_fork.sh --nightly` refuses otherwise, L-177); a build after upstream's tag (`v1.10.0-87-g<sha>`) reads below every fork release; every 23-character cut of a nightly's stamp (the controller's `SystemInfo.version`, L-166) still parses. Details in releasing.md section 2.

**Source:** `lib/OTA/src/GitHubOTA.cpp`, `common.cpp`; `src/display/plugins/WebUIPlugin.cpp`; `.github/workflows/build-nightly.yml`; `test/fork/test_ota_version_order` (T-34); SQ-05

### L-184

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (code and host tests), DERIVED (the simulator's exit cause); not run on hardware

**A test build cannot be ordered or seen by upstream's update check, so the module installs it by name (T-60, 2026-12-08).** VERIFIED (code and host tests): `compare_prerelease()` in `lib/OTA/src/semver.c` reads a hash as text, so `v1.10.0-g<sha>` is above or below another test build, or a `-gaggifree` release, by accident of the hash (`test/fork/test_ota_version_order`); GitHub's `releases/latest` skips pre-releases, and the module asks for nothing else on its `latest` channel. Hence `GM_OTA_INSTALL_TAG` (`lib/OTA/src/OtaTag.h`, `test/fork/test_ota_install_tag`), `release_fork.sh --test` and `gm.py update`. Built (module, stock envs, STM32), a `--test` dry run passed every check, and the simulator refused the request in Brew and for a malformed tag and accepted it in Standby (it downloads nothing). The simulator sometimes exits with code 13; it did so with no install request at all, when a client closed its WebSocket right after connecting (2026-12-09), so this is the simulator's web server, probably an unhandled SIGPIPE (cause DERIVED). **Not run on hardware:** no test build has been published, and the module on the machine (`v1.10.0-gaggifree1`, read over Wi-Fi 2026-12-08) lacks install by tag.

### L-195

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (code, builds, host tests, simulator), not on the machine

**The web UI's Update is refused while a process or an autotune runs or when no update is offered, and otherwise puts the machine in Standby before the download (T-55, 2026-12-09).** Behind `-DGM_OTA_START_GATE` (`display-headless-n16r8`, `display-sim`), `WebUIPlugin::handleOTAStart()` calls `startUpdate()` for a `req:ota-start` without a `tag`, on the AsyncTCP task that handles every WebSocket request. It first reserves the update: refused if one is pending or running (`updating`, `Controller::isUpdating()`; in the fork also an install by tag and `UpdateClaim`, which the controller update at start holds), otherwise it raises `ota:update:start`. From then on `Controller::isReady()` is false, so `startProcessLocked()` and `autotune()` start nothing, and `isActive()` (under the process lock) sees every process that started before. A running process (`isActive()`: shot, flush, steam, hot water, grind), `isAutotuning()` or, after them, a request for which the last update check offered nothing ("no update is offered": `ota_start_gate::offered()` over the parts `update()` would install, against `GitHubOTA::isUpdateAvailable(true)` and `(false)`, the flags `update()` itself goes by) then refuses. The offer comes last so that the process refusal shows even when nothing is offered. Refused, the reservation is given back (`ota:update:end`, `UpdateClaim::release()`) and `evt:ota-refused` with `cp`, `rid` (the request's, if any) and `reason` goes to every client. Otherwise `Controller::onOTAUpdate()`, upstream's and until now never called, runs `activateStandby()`, and the main loop downloads as before and gives the reservation back if the update ends without a restart; the machine stays in Standby then. Brew, Steam or Water mode with nothing running goes to Standby too (the heater's target drops). The decision is `src/display/core/OtaStartGate.h`. **Every way an update starts:** the web UI's and the Android app's Update and `gm.py update --latest` send `req:ota-start` without a tag (now gated); `gm.py update <tag>` had its own gate (Standby, idle, `UpdateClaim`, unchanged); the controller update at start (`ControllerSlots::machineIdle()` and the claim, unchanged); the periodic check (`WebUIPlugin::loop()`) only checks, skips while a process runs and starts nothing. No other code writes an image (`esp_ota_begin`, `Update.begin`, `ArduinoOTA`, `ElegantOTA`: only `GitHubOTA`). Before the review's finding (PR 43) a request with nothing offered went to Standby and then ended without a restart, which `gm.py update --latest` and the Android app could cause. **Left as before:** the machine's buttons still work during the download, as on upstream, so a wake-up from Standby then is possible; the web app ignores the event, so Update during a process seems to do nothing (T-73), and `gm.py update --latest` prints it as "refused to install None". **Checked:** `test_ota_start_gate` 7 cases, and 4 deliberate mutations of the offer check and the order were all caught (3 of the first version before); `test_ota_install_tag` passes; host tests 28 of 28 suites without `test_ota_loadtest`, 363 cases, 0 failed (first version); simulator with `fork/scripts/sim.sh run --ota-offer` (new: the stand-in's update check then offers an update for both boards) 17 of 17 checks (refused during a shot, a hot water run and an autotune, with the process and the mode left alone; from Brew and from Steam with nothing running, Standby and the update's phases; the claim given back, so an install by tag in Standby is still taken; the install by tag in Brew refused as before), and with the flag off in the sim 8 of them failed (first version: the update ran during the shot and the autotune, no Standby); without `--ota-offer` 6 of 6 (a shot with nothing offered refused for the shot; idle in Brew refused with "no update is offered" and left in Brew and `ready`; the install by tag taken in Standby and refused in Brew as before). The sim's `GitHubOTA` stand-in now reports the phases of `update()`; it downloads nothing, so the restart and a real download are not covered. Builds (stamp `v1.10.0-gaggifree1-37-g64445b5-dirty`): `display-headless-n16r8` 3,095,305 B / 84,740 B without the controller slot builds, web UI 786,753 B; `controller-stm32-blackpill` 159,060 B / 28,868 B and stock `controller` 735,185 B / 61,812 B, both as before. With the offer check (stamp `v1.10.0-gaggifree1-43-ga4dc8df-dirty`): `display-headless-n16r8` 3,095,385 B / 84,740 B, stock `controller` 735,185 B / 61,812 B. `fork/scripts/ci/compare_images.sh origin/master controller display-headless-8m`: the stock `controller` images are identical; the stock `display-headless-8m` firmware differs in 69 bytes, all of them the ELF SHA-256 in the app description (0xB0), the image's appended checksum and SHA-256, and four `__LINE__` constants of unchanged log calls in `WebUIPlugin.cpp` that moved down 6 and 65 lines (base lines 287, 292, 1197, 1213). Not on the machine.

**Source:** T-55; `src/display/plugins/WebUIPlugin.cpp` (`startUpdate`, `loop`); `src/display/core/OtaStartGate.h`; `src/display/core/Controller.cpp` (`onOTAUpdate`, `isReady`, `startProcessLocked`); `test/fork/test_ota_start_gate`
