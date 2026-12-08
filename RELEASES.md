# RELEASES: how the module finds updates, and how this fork publishes them

Written by T-02 (2026-12-06); T-03 added section 4 and `scripts/release_fork.sh`. T-34 (2026-12-08) brought the file up to
date for D-17: the controller's slot builds inside the module image, the ST-Link images, the nightly mode, the ordering
tests and what a pushed tag starts on the fork.

**Status (2026-12-08):** releases are back (LEDGER D-17, which replaces D-14). The module updates over Wi-Fi from the
fork's releases, as upstream's does, with Update in its web UI or in the Android app, and one module release also brings the
BlackPill's controller along (SQ-02). Test builds go out as the rolling `nightly` pre-release (L-174). **Nothing is tagged or
published yet:** SQ-05 stage 2 publishes the first release and installs it off mains, when the owner asks (hard rule 5).
Until then both boards are flashed over USB (section 1), and untagged builds stamp `v0.0.0-g<sha>` (L-166).

## 1. What the module does

`env:display-headless-n16r8` is built with three flags (`platformio.ini`), read in
`src/display/plugins/WebUIPlugin.h` and `lib/OTA/src/GitHubOTA.h`:

| Flag | Value in `display-headless-n16r8` | Default (stock envs) |
|---|---|---|
| `GM_OTA_RELEASE_URL` | `https://github.com/pvyleta/gaggimate/releases/` (the fork) | `https://github.com/jniebuhr/gaggimate/releases/` |
| `GM_OTA_DISPLAY_FIRMWARE` | `display-headless-n16r8-firmware.bin` | `display-headless-firmware.bin` (`display-firmware.bin` without `GAGGIMATE_HEADLESS`) |
| `GM_OTA_NO_CONTROLLER_UPDATE` | set | not set |

`GM_OTA_DISPLAY_FILESYSTEM` can be overridden too; the web UI ships inside the app image, so
that asset is never downloaded and the env leaves it alone.

The module has two update channels, picked in its web UI's update settings (L-174, `lib/OTA/src/GitHubOTA.cpp`):

- **`latest`** (the default) requests `<GM_OTA_RELEASE_URL>latest`, reads the `.../tag/<tag>` redirect, parses the tag after
  its `v` as a version and downloads `.../download/<tag>/<GM_OTA_DISPLAY_FIRMWARE>`. GitHub's `releases/latest` is the newest
  release that is neither a draft nor a pre-release.
- **`nightly`** requests `<GM_OTA_RELEASE_URL>tag/nightly`, which does not redirect, so it reads
  `.../download/nightly/version.txt` and downloads from `.../download/nightly/`.

On both it offers the update only when that version is above the version stamped in the running image (section 2). With no
release on the fork the redirect and `version.txt` are missing and nothing is offered.

With `GM_OTA_NO_CONTROLLER_UPDATE` upstream's controller update (an ESP32 image sent over the link) is never
offered, reported or attempted; see L-145 for where this is enforced. The controller comes with the module instead (next
section).

### How the controller is updated since SQ-02 (2026-12-08)

The module carries the controller. `display-headless-n16r8` embeds the two slot builds of its own commit
(`-DGM_CONTROLLER_SLOTS`, STM32-PORT.md 13.12 and 13.16), and at each start it brings the BlackPill to them over J1: it asks
the controller which build runs, and sends the build for the free slot, or switches back with no transfer when the other slot
already holds it. The new image runs on trial and confirms itself after 60 s; a crashing or never-confirmed image is reverted
and not sent again. Benched on the machine on 2026-12-08 (T-32, L-171, STM32-PORT.md 13.17). Since T-35 (STM32-PORT.md 13.18)
the module keeps the machine in Standby until that check has decided, for at most 60 s, and only then applies the startup mode
(the owner's is Brew): the update goes ahead at once, and the machine enters Brew as soon as the new build answers.

So a controller update is a module update, and a release carries both (section 4).

### Updating the module

**Over Wi-Fi, once SQ-05 stage 2 has run** (the first release installed off mains; PLAN section 3 rule 4):

1. Publish a release, or a nightly for a test build (section 4).
2. In the module's web UI (or the Android app), with no process running, press Update. For a nightly, set the update channel
   to `nightly` first. The module needs internet for this: the home Wi-Fi, not its own access point (D-17).
3. The module restarts on the new image, and at that start brings the controller to the build it carries (above).

As upstream: the module does not check for a running process or go to standby first, and it keeps the new image at once,
with no rollback (D-17). T-55 and T-56 propose both.

**Over USB**, the fallback, and the only way until SQ-05 stage 2 has run:

1. `scripts/build_webui.sh`, then `scripts/build_controller_images.sh`, then
   `python -m platformio run -e display-headless-n16r8`, all from the same clean commit (the build stops if the images carry
   another version stamp). `scripts/release_fork.sh --dry-run --build --ignore-tag-state <any tag>` does the same and checks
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
  skips those, whatever the tag looks like. A nightly is the opposite: a pre-release, never "latest".
- Release images must be built from the tagged, clean commit, so `git describe --tags
  --dirty --match "v*"` prints exactly the tag. A CI image built without tags (a shallow
  checkout) stamps an empty version and would offer the same release again after every update.
  `scripts/release_fork.sh` (section 4) refuses unless `git describe` equals the tag and the
  image carries that exact version string.
- A shallow clone like this one has none of upstream's `v*` tags: without a fork tag the stock envs stamp an empty version
  (L-159), the fork's two envs `v0.0.0-g<sha>` (L-166). The fork on GitHub does hold upstream's tags (`v1.10.0` and older,
  and an old `nightly` at `459b16f`), copied when it was forked; it has no releases. In a full clone `git describe` takes
  the nearest tag, so a fork tag on or before the built commit wins over upstream's.

### How the module orders these stamps

Tested on the host by `test/test_ota_version_order` (T-34, 2026-12-08: 11 cases, all pass; three deliberate mutations of the
comparison were all caught). It runs the module's own `semver_extensions.cpp` and `semver.c` unchanged and asks what
`update_required()` asks: is the published version above the running one? Results (L-174):

- Releases order by `N`, as numbers: `gaggifree2` above `gaggifree1`, `gaggifree10` above `gaggifree9`. A new upstream base
  is above everything on the old one: `v1.11.0-gaggifree1` above `v1.10.0-gaggifree9` and its later builds.
- A build after a tag, `v1.10.0-gaggifree1-<n>-g<sha>`, reads above that tag and below the next. Two such builds order by `n`,
  as numbers (`-12-` above `-3-`, `-10-` above `-9-`), whatever their hashes. A `-dirty` build reads above its commit and
  below the next commit.
- The same stamp is never offered again, so two images of the same commit cannot replace each other.
- A nightly and the releases around it: a module on the nightly `v1.10.0-gaggifree1-12-g<sha>` takes `v1.10.0-gaggifree2`
  when switched back to `latest`, but not `v1.10.0-gaggifree1`. **Going back from a nightly to the release it was built after
  is not offered**: wait for the next release, or flash over USB. A module on `v1.10.0-gaggifree2` takes only a nightly built
  after that tag.
- An untagged build `v0.0.0-g<sha>` reads below every release. The module on the machine (`v0.0.0-g8edc163`, L-171) is
  therefore offered the first release. **Two untagged builds order by the text of their hashes, not by age** (a digit ranks
  below a letter, digit runs compare as numbers), so a nightly must be built after one of the fork's tags:
  `release_fork.sh --nightly` refuses an untagged stamp, a dirty one, and HEAD at the tag itself.
- A build after upstream's tag (`v1.10.0-87-g<sha>`, a clone with upstream's tags and no fork tag) reads below every fork
  release. Unlike standard semver, this library ranks a suffixed version above the plain one (`1.10.0-gaggifree1` above
  `1.10.0`): harmless, since every fork version carries the suffix and the module reads the fork's releases only.
- A nightly's stamp is longer than the 23 characters of the controller's version that cross J1 in `SystemInfo.version`
  (L-166). Every 23-character cut of the scheme still parses, so the module does not restart over it. The System page shows
  the cut stamp; the start-up update compares the full stamp, which `INFO` carries in 64 bytes (`UartOtaSlots.h`).

## 3. Facts and limits

- The check only reads the fork's releases, so version numbers need to be monotonic within
  the fork only.
- PLAN section 3 rule 4: the web UI update is allowed once SQ-05 stage 2 has installed a release over Wi-Fi off mains.
  USB (COM3) and the ST-Link stay the fallback.
- The module needs internet to update: the home Wi-Fi, not its own access point. It checks no process and goes to no
  standby first, and it keeps the new image at once (D-17, as upstream; T-55 and T-56 proposed).
- Every release and nightly is public, test builds included (the owner's choice, D-17).
- Not run on hardware or against a live release yet: checked by builds, the strings and images in the firmware (L-145,
  L-177) and the host ordering tests (L-174). SQ-05 stage 2 is the first real run.

## 4. Publishing on the fork (T-03, T-34)

Done by hand with a local script, `scripts/release_fork.sh` (`.gitattributes` keeps it LF in the working tree, so it runs
under Git Bash even with `core.autocrlf=true`); there is no workflow. Upstream's `build.yml` and `build-nightly.yml` are
disabled on the fork (below): they sign images with a key the fork does not have, build three upstream images and push to
upstream's update server, so they are not a base for this. `scripts/release.sh` is upstream's one-off script and refuses
`v<digits>` tags, so it is not used either.

### What a release carries

| Asset | From | Use |
|---|---|---|
| `display-headless-n16r8-firmware.bin` | `.pio/build/display-headless-n16r8/firmware.bin` | The module. Its update downloads exactly this name (`GM_OTA_DISPLAY_FIRMWARE`). The web UI and the controller's two slot builds are inside the image. |
| `controller-stm32-blackpill-bootloader.bin` | `.pio/build/stm32-bootloader/firmware.bin` | The BlackPill's bootloader, for the ST-Link at `0x08000000`. Recovery only. |
| `controller-stm32-blackpill-slot-a.bin` | `scripts/gm_slot_header.py` over the slot A build the module image holds (`src/display/controllerimages/controller-a.bin`) | Slot A, header (sequence 1, confirmed) and image, for the ST-Link at `0x08004000`; erase sector 6 (`0x08040000`) as well, as `pio run -e controller-stm32-blackpill-a -t upload` does. Recovery only. |
| `version.txt` | the build's stamp, one line | Nightly only: what a module on the nightly channel compares with its own version. |

The old `controller-stm32-blackpill-firmware.bin` (the image without the bootloader, at `0x08000000`) is gone: since T-32 the
BlackPill runs the bootloader and its slots, and that image would remove them. No `filesystem.bin`, partition or ESP32
bootloader assets: the module never downloads them, and its first install is over USB.

### A release (owner, in Git Bash, in the main checkout)

1. Get to a clean commit on `master` with everything committed, merged through its pull request.
2. Tag it (annotated): `git tag -a v1.10.0-gaggifree1 -m "v1.10.0-gaggifree1"` (section 2 for the name). The tag is the
   owner's decision. `git describe --tags --dirty --match "v*"` must now print exactly that tag.
3. Build and check without publishing: `scripts/release_fork.sh --dry-run --build v1.10.0-gaggifree1`. It builds the web UI,
   the controller's slot builds (`scripts/build_controller_images.sh`), the bootloader and the module from that commit,
   checks them (below), stages the assets in `out/fork-release/<tag>/` and prints the tag push as `TODO` and the
   `gh release create` command it would run.
4. Push the tag, which makes it and its commit public: `git push origin v1.10.0-gaggifree1`. On the fork this starts only
   checks that publish nothing (below). The script never pushes; it passes `--verify-tag` to `gh`, so the release uses the
   tag already on the fork and cannot create one from the wrong commit.
5. Publish: `scripts/release_fork.sh v1.10.0-gaggifree1` (no `--build`: it checks and stages the images step 3 built). Add
   `--draft` to create it unpublished and press Publish in GitHub after a look; a draft is invisible to the module. It asks
   you to type the tag, needs `gh auth login` done, and refuses to overwrite an existing release of that tag. After you type
   it, it reads the tag on the fork again and stops if the tag moved meanwhile. The release is marked "latest", which is
   what `releases/latest` finds.
6. Update the module (section 1).

### A nightly

A test build, published as the pre-release tagged `nightly`, which replaces the one before it. Only a module set to the
nightly channel installs it (L-174). It must be built after one of the fork's release tags (section 2), so there is no
nightly before the first release.

1. Commit the build to test. It need not be on `master`: the tag push in step 3 takes the commit along.
2. `scripts/release_fork.sh --dry-run --build --nightly`. Its stamp, for example `v1.10.0-gaggifree1-3-g1a2b3c4`, goes
   into `version.txt` and into the release's title (`Nightly <stamp>`). It prints the tag move as `TODO`, then
   `gh release delete nightly` (if a nightly release exists) and `gh release create nightly ... --prerelease --latest=false`.
3. Move the tag on the fork to the commit: `git push --force origin <commit>:refs/tags/nightly` (the dry run prints it with the
   full hash). Until the first nightly, the fork's `nightly` tag is upstream's old one at `459b16f`, with no release.
4. Publish: `scripts/release_fork.sh --nightly`. It asks you to type `nightly`, deletes the current nightly release (its tag
   stays where step 3 put it) and creates the new one: `gh` creates it as a draft, uploads the assets and then publishes it,
   so a module never sees a nightly with some files missing. Between the delete and the publish there is no nightly, and a
   module that checks then finds nothing to offer. If the upload fails, the old nightly is already gone: run it again
   (T-59 would keep the old one until the new one is up). `--draft` is refused while a public nightly exists, since it
   would delete that one and publish nothing.

The rolling nightly needs GitHub's "immutable releases" off for the fork (off on 2026-12-08): with them on, the tag of a
published release can no longer move. The nightly mode checks this. Releases do not move their tags and work either way.
5. On the module: update settings, channel `nightly`, Update. To leave the nightlies, set the channel back to `latest`; the
   module then takes the next release, not the one the nightly was built after (section 2).

### What a pushed tag starts on the fork (VERIFIED 2026-12-08 with `gh api`)

Actions are on for the fork since T-38's first step (2026-12-08), which disabled upstream's publishing workflows through the
API and left their files unchanged:

| Workflow | Runs on | State on the fork | What a pushed `v*` or `nightly` tag does |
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

### What the script checks (`scripts/release_fork.sh --help`)

- What and where: a release tag matches `v<X>.<Y>.<Z>-gaggifree<N>` (section 2). The target is `origin` (read with
  `git remote get-url origin`), never `upstream`: it stops if that is `jniebuhr/gaggimate`.
- The commit: the tracked files are clean. A release: the tag exists and points at HEAD, and `git describe --tags --dirty
  --match "v*"` prints exactly the tag. A nightly: the stamp is `v<X>.<Y>.<Z>-gaggifree<N>-<n>-g<sha>`, a clean build after
  one of the fork's tags. `--build` runs only when these pass.
- The module image: starts with the ESP image byte `0xe9`; `src/display/webassets/web_ui.bin`
  is the real bundle, not the 1-byte stub, is older than the image, and the link map shows the
  image embeds all of its bytes; the image holds `github.com/<owner>/gaggimate/releases/` and
  the asset name, holds no `jniebuhr/gaggimate/releases`, and holds the release tag (or the nightly's stamp) as a whole C
  string, so a build at `<tag>-1-g...` or without tags fails.
- The controller inside it: `controller_images.h` lists two images, `scripts/embed_controller_images.py --check` accepts the
  pair (slot A and slot B builds that fit their slots, from one build), both are stamped with the same version as the
  module, neither is newer than the module image, and **the module image holds both, byte for byte**. A module built without
  them fails (it would never update the BlackPill).
- The bootloader: at most sector 0 (16 KiB), a Cortex-M vector table with the reset vector in sector 0. It carries no
  version stamp, so without `--build` the script warns that nothing shows it is this commit's build.
- Upstream's publishing workflows are disabled on the fork (above).
- On origin: the release tag, or `nightly`, points at HEAD; in a dry run a missing push is a `TODO` with the command, not a
  failure. A release of that tag must not exist yet; a nightly release is replaced, and immutable releases must be off.
- Then it stages the assets in `out/fork-release/<tag or nightly>/` (git-ignored) with `RELEASE_NOTES.md` (the commit, what
  each file is for and its SHA-256; or use `--notes-file`), and runs or prints the `gh` commands.

`--dry-run --ignore-tag-state` runs all of it before a tag exists, reporting the tag and stamp checks as warnings; it cannot
be combined with a real run.

### What was tested

- **T-03, 2026-12-06:** against the builds in `.pio/build` at HEAD, with no tag: the dry run refused; `--dry-run
  --ignore-tag-state` passed the rest and printed the command; synthetic images were refused for an upstream release URL, a
  non-Cortex-M controller file, a `v2.0.0-1-g...` stamp and the 1-byte web UI stub. `--build --skip-web` ran PlatformIO.
- **T-34, 2026-12-08:** see LEDGER L-177. Not run: a real publish, a tag push, and a module updating from a release (SQ-05
  stage 2).
