# RELEASES: how the module finds updates, and how this fork names them

Written by T-02 (2026-12-06); T-03 added section 4, the publishing steps and the script
`scripts/release_fork.sh`. Nothing has been tagged or published yet; the first tag below is a
proposal for the owner.

**Status (2026-12-07):** no tags and no releases (D-14, closes Q-15). Both boards are flashed
over the ST-Link and USB, and GitHub Actions are turned off on the fork (T-16). **Since 2026-12-08 the BlackPill gets its
updates through the module (SQ-02, section 1 below)**: flashing the module over USB is enough. The fork's two
envs name an untagged build by its commit, `v0.0.0-g<sha>[-dirty]` (L-166). Sections 2 and 4
are kept for reference in case releases come back.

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

The update check (`lib/OTA/src/GitHubOTA.cpp`) requests `<GM_OTA_RELEASE_URL>latest` (the
default channel) or `<GM_OTA_RELEASE_URL>tag/nightly`, reads the `.../tag/vX.Y.Z` redirect,
parses `X.Y.Z` as semver and offers an update when it is greater than the version stamped in
the running image. It then downloads `.../download/vX.Y.Z/<GM_OTA_DISPLAY_FIRMWARE>`. With no
release on the fork the redirect is missing and nothing is offered.

With `GM_OTA_NO_CONTROLLER_UPDATE` the STM32 controller (flashed over USB, L-137) is never
offered, reported or sent an update; see L-145 in LEDGER.md for where this is enforced.

### How the controller is updated since SQ-02 (2026-12-08)

The module carries the controller. `display-headless-n16r8` embeds the two slot builds of its own commit
(`-DGM_CONTROLLER_SLOTS`, STM32-PORT.md 13.12 and 13.16), and at each start it brings the BlackPill to them over J1: it asks
the controller which build runs, and sends the build for the free slot, or switches back with no transfer when the other slot
already holds it. The new image runs on trial and confirms itself after 60 s; a crashing or never-confirmed image is reverted
and not sent again. Benched on the machine on 2026-12-08 (T-32, L-171, STM32-PORT.md 13.17). Since T-35 (STM32-PORT.md 13.18)
the module keeps the machine in Standby until that check has decided, for at most 60 s, and only then applies the startup mode
(the owner's is Brew): the update goes ahead at once, and the machine enters Brew as soon as the new build answers.

So a controller update is a module update:

1. `scripts/build_webui.sh`, then `scripts/build_controller_images.sh`, then
   `python -m platformio run -e display-headless-n16r8`, all from the same clean commit (the build stops if the images carry
   another version stamp).
2. Flash the module over its USB-C port with the machine unplugged at the wall (`--upload-port COM3`). J1 may stay connected
   while mains is off (L-167, L-171).
3. Unplug the module's USB-C before mains goes back on. The controller update runs the next time the module starts, before
   the startup mode is applied. It waits for Standby only if the owner selects a mode during the check, or if the check takes
   over 60 s.

The ST-Link stays the way to recover the BlackPill or to change its bootloader (`-e stm32-bootloader`, then
`-e controller-stm32-blackpill-a`; that upload also erases slot B). If releases come back, the release script must embed the
slot builds in the module (T-34).

## 2. Tag scheme for the fork (owner's choice, 2026-12-07; not in use, D-14)

**In use again since 2026-12-08 (D-17, SQ-05).** T-34 brings this file up to date; until then the text below
still reads as of D-14.

**Not in use.** Later on 2026-12-07 the owner decided against tags and releases (D-14). The
fork's two envs stamp an untagged build `v0.0.0-g<sha>[-dirty]` instead (L-166). Should
releases ever be published, every such build reads as 0.0.0 and would be offered any release.

- Tags and release names are `v<upstream X.Y.Z>-gaggifree<N>`, for example
  `v1.10.0-gaggifree1`. `X.Y.Z` is the newest upstream release contained in the merged upstream
  commit (on 2026-12-07: `v1.10.0`, 2026-11-18; the branch sits on upstream `master` `459b16f`,
  five days later). `N` is the owner's own build number on that base: bump it for every fork
  release, and start again at 1 after merging a new upstream release (`v1.11.0-gaggifree1`).
- Why not the owner's own patch numbers (`v1.10.1`, ...): upstream ships patch releases too
  (`v1.7.3`, `v1.8.1`), so the names would clash, and after a merge of upstream's own `1.10.1`
  the number would no longer say which upstream the build is on. Upstream never uses the
  `-gaggifree` suffix.
- Why `N` is glued to the word: the parser (`lib/OTA/src/semver_extensions.cpp`) splits on
  dots, so `-gaggifree.1` and `-gaggifree.2` both read as `-gaggifree` and compare equal: no
  update would ever be offered.
- How the module orders these (VERIFIED 2026-12-07 by compiling the module's own
  `semver_extensions.cpp` and `semver.c` on the host with a stub `String`): `gaggifree2` is
  above `gaggifree1`, `gaggifree10` above `gaggifree9` (digit runs compare as numbers),
  `v1.11.0-gaggifree1` above `v1.10.0-gaggifree9`. A build after a tag
  (`v1.10.0-gaggifree1-3-g<sha>`) or a dirty one reads above that tag and below the next, so the
  module does not offer the release it has already passed. An empty stamp reads as 0.0.0, below
  everything. Unlike standard semver, this library ranks a suffixed version above the plain one
  (`1.10.0-gaggifree1` above `1.10.0`): harmless, since every fork version carries the suffix.
- A shallow clone like this one has no upstream `v*` tag: without a fork tag the stock envs
  stamp an empty version (LEDGER L-159), the fork's two envs `v0.0.0-g<sha>` (L-166). In a full clone, upstream's tags are in the history,
  but `git describe` takes the nearest tag, so a fork tag on the built commit wins.
- The first release would have been `v1.10.0-gaggifree1` (T-22). The tag was created locally and
  deleted unpushed when the owner decided against tags (D-14).
- Give a release the "latest" mark in GitHub, not "pre-release" or "draft": `releases/latest`
  skips those, whatever the tag looks like.
- Release images must be built from the tagged, clean commit, so `git describe --tags
  --dirty --match "v*"` prints exactly the tag. A CI image built without tags (a shallow
  checkout) stamps an empty version and would offer the same release again after every update.
  `scripts/release_fork.sh` (section 4) refuses unless `git describe` equals the tag and the
  image carries that exact version string.

## 3. Facts and limits

- The check only reads the fork's releases, so version numbers need to be monotonic within
  the fork only.
- Updating from the web UI stays off-limits until a release exists on the fork (section 4) and
  the owner has tried it with the controller link unplugged (PLAN section 3, rule 4). Flash
  over USB until then.
- Not run on hardware or against a live release; checked by build and by the strings in the
  firmware image (L-145).

## 4. Publishing a release on the fork (T-03)

Done by hand with a local script (`.gitattributes` keeps it LF in the working tree, so it runs
under Git Bash even with `core.autocrlf=true`); there is no workflow. Upstream's `build.yml` and
`build-nightly.yml` are untouched: they sign images with a key the fork does not have, build
three upstream images and push to upstream's update server, so they are not a base for this.
`scripts/release.sh` is upstream's one-off script and refuses `v<digits>` tags, so it is not
used either.

### What a release carries

| Asset | From | Use |
|---|---|---|
| `display-headless-n16r8-firmware.bin` | `.pio/build/display-headless-n16r8/firmware.bin` | The module. The web UI update downloads exactly this name (`GM_OTA_DISPLAY_FIRMWARE`). The web UI is inside the image. |
| `controller-stm32-blackpill-firmware.bin` | `.pio/build/controller-stm32-blackpill/firmware.bin` | The BlackPill, for manual DFU flashing at `0x08000000` (STM32-PORT.md section 8). Never offered or fetched over the air. |

No `filesystem.bin`, partition or bootloader assets: the module never downloads them
(RELEASES.md section 1), and the first install is over USB.

### Steps (owner, in Git Bash, in the main checkout)

1. Get to a clean commit on `master` with everything committed.
2. Tag it (annotated): `git tag -a v1.10.0-gaggifree1 -m "v1.10.0-gaggifree1"` (section 2 for
   the name). The tag is the owner's decision; see LEDGER Q-15.
   `git describe --tags --dirty --match "v*"` must now print exactly that tag.
3. Build from that exact commit. `scripts/build_webui.sh` first (the bundle in
   `src/display/webassets/` is git-ignored; a bare build links the 1-byte stub, L-136), then
   `python -m platformio run -e display-headless-n16r8 -e controller-stm32-blackpill` with
   `PYTHONUTF8=1`. Or let the script do both: add `--build`.
4. Check without publishing: `scripts/release_fork.sh --dry-run v1.10.0-gaggifree1`. Fix
   whatever it reports; it prints the `gh release create` command it would run and publishes
   nothing.
5. Push the tag and the branch, which makes them public:
   `git push origin master v1.10.0-gaggifree1`. The script does not push; it
   passes `--verify-tag` to `gh`, so the release uses the tag already on the fork and cannot
   create one from the wrong commit.
6. Publish: `scripts/release_fork.sh v1.10.0-gaggifree1` (add `--draft` to create it unpublished and
   press Publish in GitHub after looking at it; a draft is invisible to the module). It asks
   you to type the tag, needs `gh auth login` done, and refuses to overwrite an existing
   release of that tag. The release is marked "latest", which is what `releases/latest` finds.
7. Do not try the web UI update on the machine yet: PLAN section 3 rule 4 (controller link
   unplugged first). To rehearse, flash an older build over USB and update it from the web UI
   on the bench.

### Pushing the tag also starts upstream's workflows on the fork

Actions are enabled on the fork (`gh api repos/pvyleta/gaggimate/actions/permissions`:
enabled, all actions allowed; no run so far), and `build.yml` runs on every pushed `v*` tag;
`ota-testbench.yml` and `check.yml` run on every push. `build.yml` needs the secrets `UPDATE_SERVER_HOST`,
`UPDATE_SERVER_API_KEY` and `RELEASE_SIGNING_KEY`, which the fork does not have. Its upload
step posts to `${UPDATE_SERVER_HOST}/api/admin/releases/upload`, so it should fail on an empty
host, and its `release` job (which would attach upstream's stock images under upstream's asset
names) needs the build job and is then skipped. This is read from the workflow files, not
observed. Consequences: expect a red `Build` run on the tag; do not re-run it; if a release of
that tag shows up that you did not create with the script, delete it and use the script. To
avoid the runs, disable Actions for the fork in its GitHub settings, or guard the workflow
jobs (proposed card T-16). Neither is done here; upstream's workflow files are unchanged.

### What the script checks (`scripts/release_fork.sh --help`)

- The tag matches `v<X>.<Y>.<Z>-gaggifree<N>` (section 2; before 2026-12-07 the script
  wanted `v2.<minor>.<patch>`). The target is `origin` (read with
  `git remote get-url origin`), never `upstream`: it stops if that is `jniebuhr/gaggimate`.
- The tag exists, points at HEAD, the tracked files are clean, `git describe --tags --dirty
  --match "v*"` prints exactly the tag, and the tag is on origin at the same commit.
- The display image: starts with the ESP image byte `0xe9`; `src/display/webassets/web_ui.bin`
  is the real bundle, not the 1-byte stub, is older than the image, and the link map shows the
  image embeds all of its bytes; the image holds `github.com/<owner>/gaggimate/releases/` and
  the asset name, holds no `jniebuhr/gaggimate/releases`, and holds the string
  `<tag>` as a whole C string (so a build at `<tag>-1-g...` or without tags fails).
- The controller image: under 512 KiB and with a Cortex-M vector table for the F411 (stack
  pointer in RAM, reset vector in flash, Thumb bit set).
- Then it copies the two files to `out/fork-release/<tag>/` (git-ignored) under the asset
  names, writes `RELEASE_NOTES.md` there with the commit and SHA-256 sums (or use
  `--notes-file`), and runs or prints `gh release create <tag> --repo <owner>/gaggimate
  --verify-tag --title <tag> --notes-file ... --latest <two files>`.

`--dry-run --ignore-tag-state` runs all of it before a tag exists, reporting the tag-bound
checks as warnings; it cannot be combined with a real run.

### What was tested (2026-12-06, T-03)

Against the existing builds in `.pio/build` at HEAD, with no tag: the dry run refuses (five
checks fail: no tag, dirty tree, `git describe` empty, tag not on origin, image not stamped);
`--dry-run --ignore-tag-state` passes the rest and prints the command; synthetic images
showed it also refuses an upstream release URL in the image, a non-Cortex-M controller file,
a `v2.0.0-1-g...` stamp and the 1-byte web UI stub. `--build --skip-web` ran
`python -m platformio run` for both envs (up to date, same sizes and SHA-256 as before).
**Not run:** a real publish, `scripts/build_webui.sh` through `--build`, and the check that a
properly tagged build is stamped with the bare tag (no tag exists; the string match was tested
on a synthetic image only).
