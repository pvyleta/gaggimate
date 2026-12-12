# 14. No tags and no releases; builds named by their commit

- **Status:** Superseded by [ADR 17](0017-the-module-updates-over-wi-fi.md); the tag word renamed by [ADR 40](0040-releases-are-named-mateuino.md)
- **Date:** 2026-12-07
- **Decided by:** Owner
- **Was:** D-14 in the ledger

## Context

The fork had no release, and the open question Q-15 asked which tag its first one should carry. A tag scheme had been
drafted, `v<upstream X.Y.Z>-gaggifree<N>` (now [releasing.md](../runbooks/releasing.md#31-the-tag-scheme)). The module's
web UI update follows the fork's release URL (L-145), but both boards were being flashed over the ST-Link and USB
anyway.

## Decision

**No tags and no releases on the fork. Builds are named by their commit.** The fork's two envs stamp an untagged build
`v0.0.0-g<sha>[-dirty]` (L-166, T-22), and both boards are flashed over the ST-Link and USB. This replaces the tag
scheme above and closes Q-15. The local tag of the first release (on `4db45c7`, never pushed) was deleted.

## Consequences

The module's web UI update has nothing to find (L-145) and stays unused. The merge runbook (T-23) tags nothing.
[ADR 17](0017-the-module-updates-over-wi-fi.md) replaced this on 2026-12-08 with releases that the module installs over
Wi-Fi, and the tag scheme came back.
