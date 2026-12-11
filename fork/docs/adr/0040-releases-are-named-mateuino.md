# 40. Releases and the phone app are named MateUino

- **Status:** Accepted
- **Date:** 2026-12-11
- **Decided by:** Owner ("I like MateUino for the tags and the app name")

## Context

The fork's releases were named `v<X.Y.Z>-gaggifree<N>` (ADR 14, 17). The phone app (#325) needed a name of its own, because
the licence (CC BY-NC-SA 4.0) does not grant the GaggiMate name or logo, and its application id (which cannot change
later without losing the installed app and its signing line) needed one too. The owner chose **MateUino**, and wanted the
release tags to carry it: the project is "GaggiMate firmware for Gaggiuino hardware", and the product is MateUino.

## Decision

- A release is `v<X.Y.Z>-mateuino<N>`, in lower case. The module's `isInstallableTag()` (`fork/lib/gm_update/src/OtaTag.h`),
  `gm.py`'s `RELEASE_TAG`, `release_fork.sh` and `fork-apk.yml` accept this word and no longer the old one.
- The phone app is "MateUino", application id `eu.gaggimate.mobile.mateuino`, file `mateuino.apk`, signed with a key of
  its own (secrets `MATEUINO_KEYSTORE_BASE64`, `MATEUINO_KEYSTORE_PASSWORD`, `MATEUINO_KEY_ALIAS`, `MATEUINO_KEY_PASSWORD`).
- The first four releases (`-gaggifree1` to `-gaggifree4`) and the test builds before this change are removed from GitHub,
  once the first `-mateuino1` release exists and runs on the machine. Documents that only recorded what happened (the lab
  notebooks) keep the old names, since they are what was written then; every other document says "the first release",
  "the fourth release" and so on, except where it names the build the machine runs or the latest published release,
  until the old ones are removed.

## Consequences

- A module on one of the retired releases is still offered `-mateuino1` by its own Update: the comparison is by the
  words, `mateuino` sorts after `gaggifree`, and `test_ota_version_order` pins it with the module's own semver files
  (host-tested 2026-12-11). Its install-by-tag refuses a `mateuino` tag, because that firmware predates this change, but the
  normal Update does not use that.
- The release word starts with `m`, after the `g` of every test build's hash, so a release now orders above every test build
  of its base (before, `gaggifree` against a hash was an accident of the hash). The word must stay lower case: `M` sorts
  before `g`, and such a release would read older than a test build.
- Until the first `-mateuino1` release exists, the latest release is still `v1.10.0-gaggifree4`, which install by tag refuses
  now: go back from a test build with Update in the web UI or `gm.py update --latest`.
- Removing the retired releases removes the way back to that exact build by tag; the way back is then the newest
  `-mateuino<N>` release, or Gaggiuino ([rollback.md](../runbooks/rollback.md)). The BlackPill's slot-A and bootloader assets
  for the ST-Link recovery come from the newest release too ([releasing.md](../runbooks/releasing.md) section 7.6).
- Local clones that still have the retired tags keep them until `git fetch --prune --prune-tags origin`.
