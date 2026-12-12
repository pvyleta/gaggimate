# 42. The module installs any release tag that is safe in the download URL

- **Status:** Accepted
- **Date:** 2026-12-12
- **Decided by:** Owner ("if upstream puts no limits on naming, can we do the same?", #340)

## Context

Install by tag (`GM_OTA_INSTALL_TAG`, [releasing.md](../runbooks/releasing.md) section 2.3) accepted only the fork's two
shapes, a test build `v<X.Y.Z>-g<sha7>` and a release `v<X.Y.Z>-mateuino<N>`. The rename of ADR 40 therefore needed a
bridging test build, because a module on an older test build refused the new word, and every later rename would hit the
same wall.

Upstream (jniebuhr/gaggimate, checked 2026-12-12) puts no rule on names: stable releases are plain `v<X.Y.Z>`, and the
nightly is one moving release tagged `nightly` whose `version.txt` holds the `git describe` string. It needs none, because
its module never takes a tag from anyone: it follows `releases/latest` or `tag/nightly`. The fork's check exists only
because the tag is pasted into `.../releases/download/<tag>/<file>`.

## Decision

- `gm_ota::isInstallableTag()` and `gm.py`'s `RELEASE_TAG` accept any tag of at most 32 letters, digits, `.`, `_` and `-`
  that starts with a letter or a digit. That keeps the tag one path segment of the fork's own repository: no `/`, `?`,
  `#`, `%` or space, and no `.` or `..` segment. A tag no release has fails as a download, and the module keeps its build.
- A module on a test build is offered the latest release whatever its word, unless that release is itself shaped like a
  test build.
- `release_fork.sh` keeps its `-mateuino<N>` rule for the fork's own releases: it guards the ordering that the module's
  Update relies on (section 9 of releasing.md), which install by tag does not need.
- `gm.py update <tag>` waits for the tag as the version when the tag reads as one (`v<X.Y.Z>` with or without a suffix);
  for any other name, such as `nightly`, it waits for whatever version the build reports: a new one, or the same one
  once the module has restarted. Then the report says `changed: false` and that a reinstall and a rollback look alike.

## Consequences

- A later rename, or a release named like upstream's, installs by tag from a module with this firmware without a bridging
  build. Modules on older firmware still accept only the two old shapes.
- Dotted build numbers (`-mateuino.2`) still cannot be used for releases: upstream's parser keeps only what comes before
  the third dot, so all of them would compare equal and Update would never offer one (releasing.md section 9.1). They
  would install by tag.
