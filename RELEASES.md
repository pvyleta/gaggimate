# RELEASES: how the module finds updates, and how this fork names them

Written by T-02 (2026-12-06); T-03 added section 4, the publishing steps and the script
`scripts/release_fork.sh`. Nothing has been tagged or published yet; the first tag below is a
proposal for the owner.

**Status (2026-12-06):** the owner deferred releases (Q-15). Both boards are updated over USB
only, and GitHub Actions are turned off on the fork (T-16).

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

## 2. Tag scheme for the fork (proposal)

- Tags and release names are `v2.<minor>.<patch>`, with no suffix. Bump the patch for a
  firmware fix, the minor for a pin-map or flag change.
- Why major 2: upstream's latest release is `v1.10.0` (2026-12-06), this branch sits 19
  commits above it, and the fork inherited upstream's `v1.x` tags. A full clone therefore
  stamps local builds `v1.10.0-<n>-g<sha>`, which the semver check reads as a pre-release
  of 1.10.0. Any fork tag below that, such as `v0.1.0`, would never be offered. `v2.x.y` sorts
  above everything upstream has tagged and cannot collide with a future upstream `v1.x` tag.
  A shallow clone like this one has no `v*` tag, so it stamps an empty version, read as
  0.0.0: every release is newer.
- No suffix on release tags: a plain `vX.Y.Z` is greater than any pre-release of the same
  numbers, and the parser (`lib/OTA/src/semver_extensions.cpp`) splits on dots, so a suffix
  such as `-rc.1` is cut to `-rc`.
- The first release is `v2.0.0`. Create it only after the owner agrees (a tag and a release
  on the public fork are public).
- Give a release the "latest" mark in GitHub, not "pre-release" or "draft": `releases/latest`
  skips those.
- Release images must be built from the tagged, clean commit, so `git describe --tags
  --dirty --match "v*"` prints exactly `v2.0.0`. A build one commit later prints
  `v2.0.0-1-g<sha>`, which reads as older than `v2.0.0`, so the module would offer `v2.0.0`
  as an update. That is harmless for a build flashed over USB, but a CI image built without
  tags (a shallow checkout) stamps an empty version and would offer the same release again
  after every update. `scripts/release_fork.sh` (section 4) refuses unless `git describe`
  equals the tag and the image carries that exact version string.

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

1. Get to a clean commit on `stm32-blackpill-spike` with everything committed, and fetch no
   tags you do not need (`git describe --tags --match "v*"` must find nothing but your own).
2. Tag it (annotated): `git tag -a v2.0.0 -m "v2.0.0"`. The tag is the owner's decision; see
   LEDGER Q-15. `git describe --tags --dirty --match "v*"` must now print `v2.0.0`.
3. Build from that exact commit. `scripts/build_webui.sh` first (the bundle in
   `src/display/webassets/` is git-ignored; a bare build links the 1-byte stub, L-136), then
   `python -m platformio run -e display-headless-n16r8 -e controller-stm32-blackpill` with
   `PYTHONUTF8=1`. Or let the script do both: add `--build`.
4. Check without publishing: `scripts/release_fork.sh --dry-run v2.0.0`. Fix whatever it
   reports; it prints the `gh release create` command it would run and publishes nothing.
5. Push the tag and the branch, which makes them public:
   `git push origin stm32-blackpill-spike v2.0.0`. The script does not push; it passes
   `--verify-tag` to `gh`, so the release uses the tag already on the fork and cannot create
   one from the wrong commit.
6. Publish: `scripts/release_fork.sh v2.0.0` (add `--draft` to create it unpublished and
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

- The tag matches `v2.<minor>.<patch>`. The target is `origin` (read with
  `git remote get-url origin`), never `upstream`: it stops if that is `jniebuhr/gaggimate`.
- The tag exists, points at HEAD, the tracked files are clean, `git describe --tags --dirty
  --match "v*"` prints exactly the tag, and the tag is on origin at the same commit.
- The display image: starts with the ESP image byte `0xe9`; `src/display/webassets/web_ui.bin`
  is the real bundle, not the 1-byte stub, is older than the image, and the link map shows the
  image embeds all of its bytes; the image holds `github.com/<owner>/gaggimate/releases/` and
  the asset name, holds no `jniebuhr/gaggimate/releases`, and holds the string
  `<tag>` as a whole C string (so a build at `v2.0.0-1-g...` or without tags fails).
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
