# RELEASES: how the module finds updates, and how this fork names them

Written by T-02 (2026-12-06). T-03 extends it with the publishing steps. Nothing has been
tagged or published yet; the first tag below is a proposal for the owner.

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
  after every update. T-03: check out with `fetch-depth: 0` (or fetch the tags) and fail the
  job if `git describe` does not equal the tag.

## 3. Facts and limits

- The check only reads the fork's releases, so version numbers need to be monotonic within
  the fork only.
- Updating from the web UI stays off-limits until T-03 has published a release the module
  can take and the owner has tried it with the controller link unplugged (PLAN section 3,
  rule 4). Flash over USB until then.
- Not run on hardware or against a live release; checked by build and by the strings in the
  firmware image (L-145).
